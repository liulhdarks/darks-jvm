#pragma once

#include "vm/types.h"
#include "jobject.h"
#include "jclass.h"
#include "vmmutex.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class ThreadStack;
class GCCollector;

// Open-addressing map from an object's index-field address to its heap slot.
// The collector indexes every live object, so a node-based map paid one
// allocation per registration and a pointer chase per lookup; probing one
// inline array keeps both cheap.  Deletions leave tombstones that a rehash
// drops.  The map is only touched under VMLock (see ObjectHeap::ref_index).
class RefIndexTable
{
public:
	RefIndexTable() : used(0), dead(0) {}

	size_t size() const { return used; }
	size_t capacity() const { return keys.size(); }

	void clear()
	{
		keys.clear();
		values.clear();
		used = 0;
		dead = 0;
	}

	bool lookup(const OBJECT_REF *key, OBJECT_REF &value) const
	{
		if (keys.empty())
		{
			return false;
		}
		const size_t mask = keys.size() - 1;
		size_t i = HashKey(key) & mask;
		for (;;)
		{
			const OBJECT_REF *k = keys[i];
			if (!k)
			{
				return false;
			}
			if (k == key)
			{
				value = values[i];
				return true;
			}
			i = (i + 1) & mask;
		}
	}

	void set(const OBJECT_REF *key, OBJECT_REF value)
	{
		// 72% keeps a full garbage-plus-live index inside one power-of-two
		// array: growing here costs a second array next to the old one and
		// the peak is what a long steady run is charged for.
		if (keys.empty() || (used + dead + 1) * 100 > keys.size() * 72)
		{
			Grow();
		}
		Insert(key, value);
	}

	void erase(const OBJECT_REF *key)
	{
		if (keys.empty())
		{
			return;
		}
		const size_t mask = keys.size() - 1;
		size_t i = HashKey(key) & mask;
		for (;;)
		{
			const OBJECT_REF *k = keys[i];
			if (!k)
			{
				return;
			}
			if (k == key)
			{
				keys[i] = Tombstone();
				values[i] = 0;
				used--;
				dead++;
				// Keep probing bounded: a sweep that frees most entries
				// re-packs instead of leaving the array tombstone-heavy.
				if (dead > used / 2 + 1024)
				{
					Rehash(keys.size());
				}
				return;
			}
			i = (i + 1) & mask;
		}
	}

	// True when most entries are gone and the array can be compacted.
	bool sparse() const
	{
		return keys.size() > 4096 && used * 4 < keys.size();
	}

	void compact()
	{
		if (used == 0)
		{
			clear();
			return;
		}
		size_t want = 1024;
		while (want < used * 3)
		{
			want <<= 1;
		}
		Rehash(want);
	}

private:
	static const OBJECT_REF *Tombstone()
	{
		return reinterpret_cast<const OBJECT_REF *>(static_cast<uintptr_t>(1));
	}

public:
	// Stable hash of the address of an object's index field.  ShardedRefIndex
	// picks a shard with the same function, so a key always lands in one table.
	static size_t HashKey(const OBJECT_REF *p)
	{
		size_t h = reinterpret_cast<size_t>(p) >> 3;
		h *= static_cast<size_t>(0x9E3779B97F4A7C15ull);
		return h ^ (h >> 29);
	}

private:

	void Grow()
	{
		size_t want = keys.empty() ? 1024 : keys.size();
		while ((used + dead + 1) * 100 > want * 72)
		{
			want <<= 1;
		}
		Rehash(want);
	}

	void Insert(const OBJECT_REF *key, OBJECT_REF value)
	{
		const size_t mask = keys.size() - 1;
		size_t i = HashKey(key) & mask;
		size_t tomb = static_cast<size_t>(-1);
		for (;;)
		{
			const OBJECT_REF *k = keys[i];
			if (!k)
			{
				if (tomb != static_cast<size_t>(-1))
				{
					i = tomb;
					dead--;
				}
				keys[i] = key;
				values[i] = value;
				used++;
				return;
			}
			if (k == Tombstone())
			{
				if (tomb == static_cast<size_t>(-1))
				{
					tomb = i;
				}
			}
			else if (k == key)
			{
				values[i] = value;
				return;
			}
			i = (i + 1) & mask;
		}
	}

	void Rehash(size_t capacity)
	{
		std::vector<const OBJECT_REF *> old_keys;
		std::vector<OBJECT_REF> old_values;
		old_keys.swap(keys);
		old_values.swap(values);
		keys.assign(capacity, NULL);
		values.assign(capacity, 0);
		used = 0;
		dead = 0;
		for (size_t i = 0; i < old_keys.size(); i++)
		{
			const OBJECT_REF *k = old_keys[i];
			if (k && k != Tombstone())
			{
				Insert(k, old_values[i]);
			}
		}
	}

	std::vector<const OBJECT_REF *> keys;
	std::vector<OBJECT_REF> values;
	size_t used;
	size_t dead;
};


// Address -> slot map split into independent tables so allocations from many
// workers do not serialise on one lock.  The first TLAB version kept every
// insertion under VMLock, which made the thread-local batches pointless: the
// per-object index update still took the global heap lock.  A key hashes to
// exactly one shard, so lookup, insert and erase only ever touch that shard;
// whole-heap operations (rebuild, size, compaction) visit the shards one at a
// time.  All shard mutations take the shard's mutex, never VMLock, so a fast
// allocation can update the index without the heap lock.
class ShardedRefIndex
{
public:
	static const size_t kShards = 64;

	ShardedRefIndex() : shard_mutexes() {}

	size_t size() const
	{
		size_t total = 0;
		for (size_t i = 0; i < kShards; i++)
		{
			std::lock_guard<std::mutex> lk(shard_mutexes[i]);
			total += shards[i].size();
		}
		return total;
	}

	size_t capacity() const
	{
		size_t total = 0;
		for (size_t i = 0; i < kShards; i++)
		{
			std::lock_guard<std::mutex> lk(shard_mutexes[i]);
			total += shards[i].capacity();
		}
		return total;
	}

	void clear()
	{
		for (size_t i = 0; i < kShards; i++)
		{
			std::lock_guard<std::mutex> lk(shard_mutexes[i]);
			shards[i].clear();
		}
	}

	bool lookup(const OBJECT_REF *key, OBJECT_REF &value) const
	{
		if (!key)
		{
			return false;
		}
		const size_t shard = ShardOf(key);
		std::lock_guard<std::mutex> lk(shard_mutexes[shard]);
		return shards[shard].lookup(key, value);
	}

	void set(const OBJECT_REF *key, OBJECT_REF value)
	{
		if (!key)
		{
			return;
		}
		const size_t shard = ShardOf(key);
		std::lock_guard<std::mutex> lk(shard_mutexes[shard]);
		shards[shard].set(key, value);
	}

	void erase(const OBJECT_REF *key)
	{
		if (!key)
		{
			return;
		}
		const size_t shard = ShardOf(key);
		std::lock_guard<std::mutex> lk(shard_mutexes[shard]);
		shards[shard].erase(key);
	}

	bool sparse() const
	{
		for (size_t i = 0; i < kShards; i++)
		{
			std::lock_guard<std::mutex> lk(shard_mutexes[i]);
			if (shards[i].sparse())
			{
				return true;
			}
		}
		return false;
	}

	void compact()
	{
		for (size_t i = 0; i < kShards; i++)
		{
			std::lock_guard<std::mutex> lk(shard_mutexes[i]);
			if (shards[i].sparse())
			{
				shards[i].compact();
			}
		}
	}

private:
	// The top bits of the mixing hash spread adjacent object addresses over the
	// whole shard range.
	static size_t ShardOf(const OBJECT_REF *key)
	{
		return (RefIndexTable::HashKey(key) >> 57) & (kShards - 1);
	}

	RefIndexTable shards[kShards];
	mutable std::mutex shard_mutexes[kShards];
};


// Heap object table: slot index -> lpObject, slot 0 unused so that a zero
// reference means null.  Objects never move and a reference (LPOBJECT_REF) is
// the address of the object's index field, so the table only maps a stable
// slot number to the current occupant.
//
// The collector and the allocator are the only writers and they run under
// VMLock; readers are the interpreter's field/array helpers on every worker.
// Those used to take the global VMLock just to translate a reference, which
// serialized all heap reads.  The table is split into immovable 4096-slot
// chunks so a lookup needs no lock: a reader loads the published size
// (acquire), the published chunk array (acquire) and the slot (relaxed).
// A writer publishes the chunk, then the chunk array, then the size with a
// release store, so any slot the reader can address is fully constructed.
class SlotTable
{
public:
	static const size_t kChunkShift = 12;
	static const size_t kChunkSize = static_cast<size_t>(1) << kChunkShift;
	static const size_t kChunkMask = kChunkSize - 1;

	SlotTable() : count_(0), top_(NULL), top_cap_(0) {}
	~SlotTable() { clear(); }

	size_t size() const { return count_.load(std::memory_order_acquire); }

	lpObject operator[](size_t index) const
	{
		if (index >= count_.load(std::memory_order_acquire))
		{
			return NULL;
		}
		Chunk **top = top_.load(std::memory_order_acquire);
		if (!top)
		{
			return NULL;
		}
		Chunk *chunk = top[index >> kChunkShift];
		if (!chunk)
		{
			return NULL;
		}
		return chunk->slots[index & kChunkMask].load(std::memory_order_acquire);
	}

	// Reserve slots up front; chunks are created on first write and every
	// unwritten slot reads as NULL.  Only used by ObjectHeap::initialize.
	void assign(size_t slots, lpObject value)
	{
		clear();
		EnsureTop(slots);
		count_.store(slots, std::memory_order_release);
	}

	// Makes [first, last) addressable: creates the chunks covering it and
	// publishes a size of at least last.  A caller that hands slots out from a
	// thread-local batch reserves the whole batch once, then fills each slot
	// with Put without taking the table's writer lock again.  Callers serialise
	// Reserve with the other writers.
	void Reserve(size_t first, size_t last)
	{
		if (last <= first)
		{
			return;
		}
		const size_t current = count_.load(std::memory_order_relaxed);
		EnsureTop(last);
		const size_t first_chunk = first >> kChunkShift;
		const size_t last_chunk = (last - 1) >> kChunkShift;
		for (size_t c = first_chunk; c <= last_chunk; c++)
		{
			EnsureChunk(c << kChunkShift);
		}
		if (last > current)
		{
			count_.store(last, std::memory_order_release);
		}
	}

	// Fills a slot below size() whose chunk was created by Reserve.  The caller
	// owns the slot exclusively; the release store pairs with the readers'
	// acquire load, so an object published this way is visible once a reader
	// reaches the handshake that orders it with the publisher.
	void Put(size_t index, lpObject value)
	{
		Chunk **top = top_.load(std::memory_order_acquire);
		Chunk *chunk = top[index >> kChunkShift];
		chunk->slots[index & kChunkMask].store(value, std::memory_order_release);
	}

	// Writer-side publish.  The slot is stored before the size that covers it
	// becomes visible, so a reader that can address the slot sees the value.
	void Set(size_t index, lpObject value)
	{
		const bool grow = index >= count_.load(std::memory_order_relaxed);
		if (grow)
		{
			EnsureTop(index + 1);
		}
		Chunk *chunk = EnsureChunk(index);
		chunk->slots[index & kChunkMask].store(value, std::memory_order_release);
		if (grow)
		{
			count_.store(index + 1, std::memory_order_release);
		}
	}

	void clear()
	{
		Chunk **top = top_.exchange(NULL, std::memory_order_acq_rel);
		if (top)
		{
			for (size_t i = 0; i < top_cap_; i++)
			{
				delete top[i];
			}
			delete[] top;
		}
		for (size_t i = 0; i < old_tops_.size(); i++)
		{
			delete[] old_tops_[i];
		}
		old_tops_.clear();
		count_.store(0, std::memory_order_release);
		top_cap_ = 0;
	}

private:
	struct Chunk
	{
		std::atomic<lpObject> slots[kChunkSize];

		Chunk()
		{
			for (size_t i = 0; i < kChunkSize; i++)
			{
				slots[i].store(NULL, std::memory_order_relaxed);
			}
		}
	};

	void EnsureTop(size_t slots)
	{
		size_t need = (slots + kChunkMask) >> kChunkShift;
		if (need == 0)
		{
			need = 1;
		}
		if (top_.load(std::memory_order_relaxed) && need <= top_cap_)
		{
			return;
		}
		size_t cap = top_cap_ ? top_cap_ : 1024;
		while (cap < need)
		{
			cap <<= 1;
		}
		Chunk **next = new Chunk *[cap]();
		Chunk **old = top_.load(std::memory_order_relaxed);
		if (old)
		{
			memcpy(next, old, top_cap_ * sizeof(Chunk *));
			// Readers may still hold the old array; keep it until clear().
			old_tops_.push_back(old);
		}
		top_cap_ = cap;
		top_.store(next, std::memory_order_release);
	}

	Chunk *EnsureChunk(size_t index)
	{
		const size_t chunk_index = index >> kChunkShift;
		Chunk **top = top_.load(std::memory_order_relaxed);
		Chunk *chunk = top[chunk_index];
		if (!chunk)
		{
			chunk = new Chunk();
			top[chunk_index] = chunk;
		}
		return chunk;
	}

	std::atomic<size_t> count_;
	std::atomic<Chunk **> top_;
	size_t top_cap_;
	std::vector<Chunk **> old_tops_;
};

// ObjectHeap owns every Java object. References (LPOBJECT_REF) are pointers to
// an object's "index" field, so objects must never move; the collector is a
// non-moving mark-sweep.
//
// Configuration (environment, DARKS_JVM_* style):
//   DARKS_JVM_GC=0               disable automatic (allocation-triggered) GC
//   DARKS_JVM_GC_IMPL=NAME       collector: cms (default) or marksweep
//   DARKS_JVM_GC_THRESHOLD=N     collection threshold in heap bytes (default 4 MiB)
//   DARKS_JVM_REFINDEX=MODE      reference index maintenance: incremental
//                                (default) or full (rebuild on every collection)
//   DARKS_JVM_MARK=MODE          marking: incremental (default, sliced pauses)
//                                or stw (one stop-the-world pause)
//   DARKS_JVM_GC_LOG=1           log every collection and a final summary to stderr
//   DARKS_GCSTATS=1              log per-collection STW phase breakdown
class ObjectHeap
{

public:
	// Heap references are indices into this table; slot 0 is unused so that a
	// zero reference means "null".
	SlotTable objs;

	OBJECT_REF sequence;

public:
	ObjectHeap()
	{
		sequence = 1;
		collector = NULL;
		requested_initial_heap = 0;
		requested_max_heap = 0;
		initial_heap_bytes = 0;
		max_heap_bytes = 0;
		oom_in_progress = false;
		gc_enabled = true;
		gc_log = false;
		in_gc = false;
		no_gc_depth = 0;
		base_threshold = 4 * 1024 * 1024;
		threshold = base_threshold;
		live_bytes = 0;
		ref_index_incremental = true;
		ref_index_shrink_pending = false;
		lazy_sweep = true;
		incremental_mark = true;
		mark_cycle_active = false;
		mark_cycle_allocs = 0;
		cycle_root_ms = 0;
		cycle_mark_ms = 0;
		cycle_setup_ms = 0;
		cycle_pause_sum_ms = 0;
		cycle_pause_max_ms = 0;
		cycle_preworld_ms = 0;
		cycle_pauses = 0;
		cycle_recorded = 0;
		cycle_dropped_before = 0;
		gc_barrier_owned = false;
		cms_mode = false;
		cms_init_ms = 0.0;
		cms_final_ms = 0.0;
		cms_mark_wall_ms = 0.0;
		cms_world_stopped.store(false);
		cms_abort_requested.store(false);
		cms_cycle_running.store(false);
		cms_mark_complete.store(true);
		cms_gc_deferred.store(false);
		cms_marker_thread.store(0);
		cms_mark_steps.store(0);
		cms_mark_allocs.store(0);
		cms_failures.store(0);
		cms_sweep_pending = false;
		cms_sweep_hi = 0;
		cms_sweep_cursor = 0;
		cms_sweep_freed_bytes = 0;
		cms_sweep_freed_objects = 0;
		cms_swept_slots = 0;
		cms_sweep_ms = 0.0;
		cms_object_bytes_in_pause = 0;
		cms_final_gate.store(false);
		cms_final_gate_open.store(true);
		cms_final_gate_waiting.store(false);
		ref_index_repairs = 0;
		ref_index_shrinks = 0;
		gc_runs = 0;
		gc_freed_total = 0;
		gc_freed_last = 0;
		live_objects = 0;
		root_thread_ms = 0;
		root_static_ms = 0;
		root_cp_ms = 0;
		root_temp_ms = 0;
		root_global_ms = 0;
		root_jni_ms = 0;
		init_root_thread_ms = 0;
		init_root_static_ms = 0;
		init_root_cp_ms = 0;
		init_root_temp_ms = 0;
		init_root_global_ms = 0;
		init_root_jni_ms = 0;
		root_jni_frames = 0;
		root_jni_refs = 0;
		root_jni_max_env_refs = 0;
		init_root_jni_frames = 0;
		init_root_jni_refs = 0;
		root_scan_initial = false;
		cms_init_setup_ms = 0.0;
		cms_init_roots_ms = 0.0;
		// The first scan rebuilds from the pools so constants resolved
		// before the cache existed are still found.
		class_pool_roots_dirty = true;
		class_pool_classes = 0;
		class_pool_entries = 0;
		static_roots_dirty = true;
		root_stacks = 0;
		root_static_fields = 0;
		root_classes = 0;
		root_cp_entries = 0;
		root_cp_strings = 0;
		root_temp_slots = 0;
		root_global_count = 0;
		root_jni_envs = 0;
	}

	~ObjectHeap();

	bool initialize(int init_size);

	// -Xms/-Xmx in bytes before initialize(); 0 means ergonomics.  The
	// launcher resolves the command line, gc_tests leaves both at 0.
	void SetHeapLimits(size_t initial_bytes, size_t max_bytes);

	// Stop-the-world mark-sweep over the registered thread stacks, static
	// fields, constant-pool strings and temporary (native/C++) roots.
	// reason is diagnostic only: it labels the trigger in DARKS_GCSTATS output.
	void gc(const char *reason = "explicit");

	bool NewObject(lpClass clazz, LPOBJECT_REF &object_ref);

	bool NewArrayObject(int size, lpClass clazz, LPOBJECT_REF &object_ref);

	bool NewObjectArrayObject(int size, lpClass clazz, LPOBJECT_REF &object_ref);

	bool NewMultiArrayObject(LPINT32 nums, int count, lpClass clazz, LPOBJECT_REF &object_ref);

	bool NewStringObject(LPSTR data, int length, LPOBJECT_REF &object_ref);

	bool NewStringObject(unsigned short*data, int length, LPOBJECT_REF &object_ref);

	bool GetObject(LPOBJECT_REF obj_ref, lpObject &obj)
	{
		if (!obj_ref)
		{
			obj = NULL;
			return false;
		}
		return GetObject(*obj_ref, obj);
	}

	// ---- GC roots ---------------------------------------------------------
	// A root slot is the address of a variable holding an LPOBJECT_REF. The
	// heap re-reads the slot on every collection, so callers may register the
	// slot before the reference is assigned. Callers must remove the slot
	// before the variable goes out of scope.
	void AddRootSlot(LPOBJECT_REF *slot);
	void RemoveRootSlot(LPOBJECT_REF *slot);

	// Every StringConstant registers its java/lang/String here when the
	// constant is first resolved.  The constant pool then holds a permanent
	// strong reference, so the collector can mark this list instead of
	// walking every class constant again on each pause.
	void RegisterClassPoolStringRoot(LPOBJECT_REF *slot);
	// A class or its loader went away: rebuild the list from the remaining
	// constant pools on the next collection.  Class unloading is not
	// implemented yet, but the hook keeps the cache correct for it.
	void InvalidateClassPoolStringRoots();
	// A class joined a loader: its pool now contributes entries to the
	// inventory the stats report, so keep the totals exact without walking
	// every pool on each pause.
	void NoteClassPoolLoaded(size_t entries);

	// Static fields keep a permanent FieldValue per name, so a reference-typed
	// one can register its value slot once.  The collector walks the slots
	// instead of the string-keyed table and falls back to a rebuild when a
	// slot is replaced or the table is cleared.
	void RegisterStaticRootSlot(lpFieldValue fv);
	void InvalidateStaticRootSlots();

	// ---- JNI reference management ----------------------------------------
	// Global references are strong roots; weak globals are tracked but do not
	// keep their referent alive.
	void AddGlobalRef(LPOBJECT_REF ref);
	void RemoveGlobalRef(LPOBJECT_REF ref);
	void AddWeakGlobalRef(LPOBJECT_REF ref);
	void RemoveWeakGlobalRef(LPOBJECT_REF ref);
	bool IsGlobalRef(LPOBJECT_REF ref) const;
	bool IsWeakGlobalRef(LPOBJECT_REF ref) const;

	// A root that lives in a heap slot the collector can address directly: the
	// value of a reference-typed static field, or the String a constant pool
	// resolved.  The slot address stays valid while its owner lives, so a scan
	// reads the slot instead of walking the owner's table.  The remembered
	// index lets an unchanged value skip the reference-index lookup; it is
	// revalidated against the slot's object before it is used.
	struct RootSlot
	{
		LPOBJECT_REF *slot;
		OBJECT_REF index;
	};

	// A strong JNI global reference.  The entry itself keeps the object alive,
	// so the slot resolved when the reference was added stays valid until the
	// reference is deleted.
	struct GlobalRootEntry
	{
		LPOBJECT_REF ref;
		OBJECT_REF index;
	};

	void RegisterThreadStack(ThreadStack *stack);
	void UnregisterThreadStack(ThreadStack *stack);
	// Diagnostic: copies the registered stacks so a caller can walk them
	// without holding the heap lock while formatting frames.
	void SnapshotThreadStacks(std::vector<ThreadStack *> &out);

	// Nested no-collect regions. Native code may hold JNI references that
	// are not visible to the collector, so automatic collection is deferred
	// while a native method runs.
	void PushNoGc();
	void PopNoGc();

	// Marks the object referenced by "ref" if it still points at the index
	// field of a live object. Never dereferences unknown memory.
	void MarkObjectRef(LPOBJECT_REF ref);

	// Marks a slot whose index is already known and kept alive by a root.
	void MarkRefIndex(OBJECT_REF idx);
	// Marks "ref" through a remembered value/index pair, revalidating the pair
	// against the slot's object before trusting it.
	void MarkObjectRefHinted(LPOBJECT_REF ref, OBJECT_REF &hint);

	// ---- reference index --------------------------------------------------
	// ref_index maps the address of an object's index field (LPOBJECT_REF) to
	// the object's slot, so a candidate pointer can be validated without
	// dereferencing it.  It is bookkeeping only: the entries are never roots
	// and never keep an object alive.
	//
	// Since M2b the index is maintained incrementally when an object is
	// registered and when the sweep frees it, instead of being rebuilt from
	// the whole slot vector at every collection.  DARKS_JVM_REFINDEX=full
	// restores the per-collection rebuild (the M2a behaviour) as a fallback.
	//
	// Concurrency: every mutation (Register/ReleaseSlot/sweep) and every read
	// (MarkObjectRef, ProcessWeakReferences, the helpers below) happens under
	// VMLock while the world is either running without a collection or stopped
	// at a safepoint, so one lock serializes them.  M3's concurrent marker has
	// to keep that rule or introduce its own read protocol; nothing here is
	// safe to touch without VMLock.
	//
	// Returns the slot recorded for a candidate address, false when the
	// address is not the index field of a live object.
	bool LookupRefIndex(const OBJECT_REF *candidate, OBJECT_REF &index) const;

	size_t RefIndexEntries() const { return ref_index.size(); }
	bool RefIndexIncremental() const { return ref_index_incremental; }
	// Number of times the incremental index had to be rebuilt because it
	// disagreed with the live object table; zero in a healthy run.
	size_t RefIndexRepairs() const { return ref_index_repairs; }
	// Diagnostic/test hook: compares the index against a rebuild from the slot
	// vector.  O(slots), so it is not used on the collection path.
	bool RefIndexMatchesHeap() const;

	// ---- lazy sweep -------------------------------------------------------
	// A collection records the dead slots instead of freeing them inside the
	// pause; the objects are destroyed in bounded chunks from the allocation
	// path and right after the world resumes.  DrainPendingFreeAll finishes
	// the work immediately (tests use it before checking the heap invariants).
	// While a slot is pending its object is still in objs[] but marked dead:
	// it is unreachable, so no mutator can touch it, and the slot is not
	// reused until the object has been destroyed.
	void DrainPendingFreeAll();
	size_t PendingFreeCount() const
	{
		VMLock lk;
		return pending_free.size();
	}
	bool LazySweepEnabled() const { return lazy_sweep; }
	bool IncrementalMarkEnabled() const { return incremental_mark; }
	// True while a sliced marking cycle has not reached its final pause.
	bool MarkCycleActive() const { return mark_cycle_active; }
	// Overwritten references the write barrier journaled in the last cycle.
	size_t LastCycleRecords() const { return cycle_recorded; }

	// ---- concurrent (CMS-lite) collector --------------------------------
	// Selected with DARKS_JVM_GC_IMPL=cms, the default.  CmsCollector drives
	// the cycle on a dedicated marker thread: the initial and final marks are
	// stop-the-world, the trace and the sweep of the dead set run while the
	// mutator keeps executing.  DARKS_JVM_GC_IMPL=marksweep selects the sliced
	// stop-the-world collector instead.
	const char *CollectorName() const;
	bool CmsEnabled() const { return cms_mode; }
	// Background trace steps the marker thread completed in the last cycle.
	size_t CmsMarkSteps() const { return cms_mark_steps.load(); }
	// Objects allocated and registered while a concurrent mark was open.
	size_t CmsAllocationsDuringMark() const { return cms_mark_allocs.load(); }
	// Cycles that fell back to a full stop-the-world mark-sweep because the
	// SATB journal overflowed or the heap came within 1/8 of -Xmx.
	size_t CmsConcurrentFailures() const { return cms_failures.load(); }
	// Thread that ran the background trace (0 before the first cycle).  The
	// test suite compares it against the collecting thread to prove the mark
	// did not run on the caller.
	unsigned long long CmsMarkerThreadId() const { return cms_marker_thread.load(); }
	// Set while a concurrent cycle owns the collector.
	bool CmsCycleActive() const { return cms_cycle_running.load(); }
	// Set when the marker drained the trace graph (remark still pending).
	bool CmsMarkComplete() const { return cms_mark_complete.load(); }
	// Set when the open cycle has to end in a full stop-the-world pass.
	bool CmsAbortRequested() const { return cms_abort_requested.load(); }
	// Stop-the-world portions of the last concurrent cycle, in milliseconds.
	double CmsLastInitPauseMs() const { return cms_init_ms; }
	double CmsLastFinalPauseMs() const { return cms_final_ms; }
	double CmsLastMarkWallMs() const { return cms_mark_wall_ms; }
	// Dead set of the last cycle: the final pause only records the scan range,
	// the sweeper thread classifies and destroys the slots.  These counters
	// make that split observable (the final pause must not walk the heap).
	size_t CmsLastSweptObjects() const { return cms_sweep_freed_objects; }
	size_t CmsLastSweptSlots() const { return cms_swept_slots; }
	double CmsLastSweepMs() const { return cms_sweep_ms; }
	size_t CmsObjectBytesInPause() const { return cms_object_bytes_in_pause.load(); }
	// True between a successful final mark and the end of its deferred sweep.
	bool CmsSweepPending() const { return cms_sweep_pending.load(); }
	// An object adopted a new name-keyed value after it was registered, so its
	// ObjectBytes grew.  The incremental live size has to grow with it, or the
	// deferred sweep (which subtracts the current size) would drive it below
	// the real live size.  Called by JObject::AdoptFieldValue.
	void AccountFieldGrowth(size_t bytes);
	// Bytes ObjectBytes() attributes to one name-keyed value; adopting a new
	// name grows a registered object by exactly this much.
	static size_t FieldEntryBytes() { return sizeof(FieldValue) + 32; }

	// ---- test hooks -------------------------------------------------------
	// Runs the allocation-triggered path once, so the suite can exercise the
	// deferred request without depending on allocation sizes.
	void MaybeGCForTest() { MaybeGC(); }
	// True while a threshold request that arrived under VMLock waits for the
	// next allocation outside the lock.
	bool GcRequestPending() const { return cms_gc_deferred.load(); }
	size_t GcThreshold() const { return threshold; }
	// Pins the allocation threshold so a test can cross it with a known
	// amount of garbage; a collection recomputes it from the live heap.
	void SetGcThresholdForTest(size_t bytes) { threshold = bytes; }
	// Holds the final mark at its start until OpenCmsFinalGateForTest() runs.
	// The world is still running there, so a test can add a stack root after
	// the initial snapshot and prove the final re-read keeps it alive without
	// depending on thread scheduling.
	void SetCmsFinalGateForTest(bool hold)
	{
		cms_final_gate_open.store(!hold);
		cms_final_gate.store(hold);
	}
	void OpenCmsFinalGateForTest() { cms_final_gate_open.store(true); }
	bool CmsFinalGateReached() const { return cms_final_gate_waiting.load(); }
	// Recomputes the live size by summing ObjectBytes over the object table so
	// a test can compare it with the incrementally maintained live_bytes.  A
	// settled heap must match exactly; do not call while a collection runs.
	size_t MeasureLiveBytesForTest() const;

	// ---- statistics -------------------------------------------------------
	size_t LiveBytes() const { return live_bytes; }
	size_t LiveObjectCount() const { return live_objects.load(); }
	int GcRuns() const { return gc_runs; }
	size_t TotalFreedBytes() const { return gc_freed_total; }
	size_t LastFreedBytes() const { return gc_freed_last; }
	bool GcEnabled() const { return gc_enabled; }

private:

	bool Register(lpObject obj, LPOBJECT_REF &object_ref);

	// Shadow TLAB counter: every successful registration is charged to a
	// per-thread batch so the hit/refill rate of thread-local slot batches can
	// be measured on a real workload before the allocator switches to them.
	// It never allocates or publishes a slot; DARKS_TLAB_SHADOW=1 enables it.
	void NoteTlabShadow();

	// Destroys up to max_objects of the dead objects recorded by the last
	// collection.  The caller holds VMLock.
	void SweepPending(size_t max_objects);

	// Index maintenance.  IndexObject is a no-op in "full" mode; UnindexObject
	// always removes the entry so the index equals the live set after a
	// collection in both modes.  ReleaseSlot unregisters an object whose
	// construction failed after Register (slot returned to free_indices,
	// index entry removed).
	void IndexObject(lpObject obj);
	void UnindexObject(lpObject obj);
	void ReleaseSlot(lpObject obj);
	void RebuildRefIndex();
	// Rebuilds the index if it disagrees with the live object table.
	void RepairRefIndexIfNeeded();
	// Rehashes the map after a collection freed most of its entries.  Runs on
	// the next allocation, never inside a pause.
	void MaybeShrinkRefIndex();

	// Creates one array dimension. level is the index into nums; the array
	// class name must contain (count - level) leading '[' characters.
	bool CreateArrayDimension(lpClass array_class, LPINT32 nums, int level, int count,
	                          LPOBJECT_REF &object_ref);

	// Reference -> object.  This is the hot path of every field, array and
	// dispatch-receiver access, so it is inline: callers skip the call and
	// the duplicate null test.  The slot lookup itself is lock-free (see
	// SlotTable).
	bool GetObject(OBJECT_REF obj_ref, lpObject &obj)
	{
		if (obj_ref <= 0)
		{
			obj = NULL;
			return false;
		}
		lpObject found = objs[static_cast<size_t>(obj_ref)];
		obj = found;
		return found != NULL;
	}

	// Triggers a collection when the live heap size reaches the threshold.
	void MaybeGC();

	// Mark-sweep implementation, invoked through the selected collector.
	void CollectMarkSweep(const char *reason);
	// One stop-the-world collection (DARKS_JVM_MARK=stw).
	void CollectMarkSweepSTW(const char *reason);

	// ---- concurrent (CMS-lite) cycle --------------------------------------
	// CmsCollector owns the driver; these helpers split one collection into
	// its four phases.  The initial and final marks stop the world, the mark
	// steps and the sweep of the dead set run on the collector's background
	// threads while the mutator keeps executing.
	//
	// Lock protocol (documented in gc_cms_lite.md):
	//   * gc_mutex serialises whole collections.  CmsCycleEnter holds it from
	//     the initial mark to the end of the sweep.
	//   * VMLock protects every heap structure.  The marker takes it for one
	//     bounded step at a time and drops it between steps, so mutator
	//     threads interleave with the trace.
	//   * The marker thread is not a scheduler worker: SafepointBegin never
	//     waits for it, and it parks while a pause is in progress.
	bool CmsCycleEnter();
	void CmsCycleLeave();
	// Initial mark: pre-collection sweep of the previous dead set, root
	// snapshot and SATB enable, inside one stop-the-world pause.
	void CmsInitMark(const char *reason);
	// One bounded background trace step.  Returns false when the marker has
	// nothing left to do, the cycle was aborted, or a pause is in progress.
	bool CmsMarkStep(size_t max_objects, double max_ms);
	// Final mark: drain the journal, re-scan the roots and process weak
	// references inside one pause.  The dead set is not classified here: the
	// pause only records the slot range and the sweeper does the walk.
	// Returns false when the cycle has to be retried as a full STW
	// mark-sweep (concurrent mode failure).
	bool CmsFinalMark(const char *reason);
	// Destroys up to max_objects pending dead objects under VMLock.  With a
	// deferred CMS dead set max_objects bounds the slots it examines.
	void CmsSweepStep(size_t max_objects);
	// Classifies and frees up to max_slots slots of the deferred CMS dead set
	// (unbounded when max_slots is (size_t)-1).  Holds VMLock.
	void CmsSweepScanLocked(size_t max_slots);
	// Ends the deferred sweep: publishes the exact live size, adapts the
	// threshold and prints the per-cycle statistics.  Holds VMLock.
	void CmsFinishSweepLocked();
	// Prints the live objects per class after a sweep (DARKS_HEAPHISTO).
	// Diagnostic only: walks the whole slot table, so it stays off unless the
	// environment asks for it.
	void DumpHeapHistogram();
	// Records the thread that is about to run the background trace.
	void CmsSetMarkerThread();
	// Aborts the open cycle; the final mark turns it into a full STW pass.
	void CmsRequestAbort();
	void CmsAbandonCycle();

	// ---- incremental (sliced) marking -------------------------------------
	// A cycle runs as a sequence of bounded pauses: the first one snapshots
	// the roots and drains a slice of the mark stack, later pauses drain more
	// slices while the mutator keeps running, and the pause that empties the
	// stack re-reads every root, clears weak referents and sweeps.  Objects
	// allocated while the cycle is open are marked as they are registered
	// ("allocate black").  Edges the mutator overwrites are journaled by the
	// SATB write barrier (overwritten value only) and drained here, so an
	// object that was reachable when the cycle opened stays reachable even if
	// its last edge is moved into an already scanned object and the source
	// edge is dropped.  The final root re-read covers plain stack/operand
	// slots, which can be filled without any heap store.
	void RunMarkPause(const char *reason);
	void ContinueMarkCycle();
	// Drains at most max_objects entries of the mark stack (and stops after
	// max_ms of trace work).  Holds VMLock.  Returns the number scanned.
	size_t ScanMarkSlice(size_t max_objects, double max_ms);
	// Scans one marked object and pushes its references.  Holds VMLock.
	void ScanMarkedObject(OBJECT_REF idx);
	// Marks an object allocated while a cycle is active (allocate black), so
	// the sweep cannot reclaim it and its children are scanned by a slice.
	void MarkNewObjectLocked(lpObject obj);
	// Prints the short per-pause [gcpause] line (DARKS_GCSTATS output).
	void PrintSliceStat(const char *reason, const char *phase, double stw_ms,
	                    double roots_ms, double mark_ms, size_t records);

	friend class MarkSweepCollector;
	friend class CmsCollector;

	void AccountAllocation(lpObject obj);

	// Publishes an already constructed, still unreachable object: checks -Xmx,
	// reserves its slot and charges the live accounting in one short VMLock.
	// Construction runs before this so the lock is not held across the C++
	// allocation of the object or its array payload.
	bool AdmitObject(lpObject obj, LPOBJECT_REF &object_ref);

	// ---- thread-local slot batches (TLAB) ---------------------------------
	// True when a lock-free admission cannot race the collector: the calling
	// thread is a scheduler worker outside native code (so the next
	// stop-the-world pause will wait for it) and no cycle or deferred sweep is
	// using the shareable structures.
	bool FastTrackEligible() const;
	// Takes the next slot from the calling worker's batch, refilling it under
	// a short VMLock when exhausted.  Returns false only when the refill found
	// no slot at all.
	bool AcquireTlabSlot(OBJECT_REF &slot);
	// Refills the calling worker's batch from the recycled slots and the slot
	// sequence.  Holds VMLock: it drains the lazy dead set and reserves the new
	// slots' chunks so the per-object publish needs no lock.
	bool RefillTlab();
	// Charges bytes to the live accounting without the heap lock, refusing when
	// the reservation would cross -Xmx.
	bool TryChargeBytes(size_t bytes);
	// Fast admission: batch slot + live charge + slot/index publish with no
	// VMLock.  Returns false when the caller must use the locked path.
	bool AdmitFast(lpObject obj, LPOBJECT_REF &object_ref);

	void ConfigureFromEnvironment();

	// Resolves the heap limits from the requested -Xms/-Xmx values, falling
	// back to JDK ergonomics (25% / 1.5625% of physical memory).
	void ResolveHeapLimits();

	// True when allocating extra bytes would cross -Xmx.  May finish part of a
	// deferred dead set first so the answer uses the real live size.
	bool WouldExceedMax(size_t extra);

	// Installs java.lang.OutOfMemoryError("Java heap space") as the pending
	// exception.  Allocations made while the error is being built bypass the
	// limit so the error object itself can always be created.
	void ThrowHeapOOM();

	void MarkRoots(bool initial = false);

	// Clears unreachable referents and enqueues the affected
	// java.lang.ref.Reference objects on their ReferenceQueue.
	void ProcessWeakReferences();

	void MarkStaticRoots();
	void MarkConstantPoolRoots();
	void MarkThreadStackRoots();
	void MarkTemporaryRoots();
	void MarkGlobalRefs();
	void MarkJniLocalRoots();

	size_t ObjectBytes(lpObject obj) const;

	// Byte per slot: the marker thread sets bits while the mutator allocates
	// (allocate-black).  Both sides hold VMLock for every access, and a byte
	// per object avoids the packed-word read-modify-write of vector<bool>.
	std::vector<unsigned char> marked;
	std::vector<OBJECT_REF> mark_stack;
	std::vector<OBJECT_REF> weak_reference_objects;
	ShardedRefIndex ref_index;
	bool ref_index_incremental;
	bool ref_index_shrink_pending;
	bool lazy_sweep;
	bool incremental_mark;
	std::atomic<bool> mark_cycle_active;
	std::atomic<size_t> mark_cycle_allocs;
	// Accumulated over the pauses of one cycle, printed on the final
	// [gcstat] line.
	double cycle_root_ms;
	double cycle_mark_ms;
	double cycle_setup_ms;
	double cycle_pause_sum_ms;
	double cycle_pause_max_ms;
	double cycle_preworld_ms;
	size_t cycle_pauses;
	// Trace budget of the current cycle, fixed in its first pause.
	size_t cycle_slice_budget;
	// References drained from the write barrier over the whole cycle, and the
	// overflow counter seen when it opened.
	size_t cycle_recorded;
	unsigned long long cycle_dropped_before;
	// True when this cycle enabled the barrier itself, so it also disables it.
	bool gc_barrier_owned;
	// Cycle-start snapshots repeated on the final [gcstat] line so the pause
	// accounting still describes the whole collection.
	size_t cycle_slots_before;
	size_t cycle_free_before;
	size_t cycle_live_bytes_before;
	size_t cycle_live_objects_before;
	size_t cycle_threshold_before;
	std::string cycle_trigger_frame;
	std::chrono::steady_clock::time_point cycle_gc_start;
	size_t ref_index_repairs;
	size_t ref_index_shrinks;

	std::vector<OBJECT_REF> pending_free;
	std::vector<OBJECT_REF> free_indices;
	std::vector<LPOBJECT_REF *> root_slots;
	std::vector<GlobalRootEntry> global_refs;
	std::vector<LPOBJECT_REF> weak_global_refs;
	std::vector<RootSlot> class_pool_string_roots;
	bool class_pool_roots_dirty;
	size_t class_pool_classes;
	size_t class_pool_entries;
	std::vector<RootSlot> static_root_slots;
	bool static_roots_dirty;
	std::vector<ThreadStack *> thread_stacks;

	std::recursive_mutex gc_mutex;
	// Read by the lock-free MaybeGC fast path on every allocation, so the
	// flags it consults are atomic.  They change only around collections and
	// their values are advisory for the fast path (a stale read falls back to
	// the locked path).
	std::atomic<bool> gc_enabled;
	bool gc_log;
	std::atomic<bool> in_gc;
	std::atomic<int> no_gc_depth;
	GCCollector *collector;
	size_t requested_initial_heap;
	size_t requested_max_heap;
	size_t initial_heap_bytes;
	size_t max_heap_bytes;
	std::atomic<bool> oom_in_progress;
	size_t base_threshold;
	std::atomic<size_t> threshold;
	std::atomic<size_t> live_bytes;
	int gc_runs;
	size_t gc_freed_total;
	size_t gc_freed_last;
	// Incremented by fast admissions without VMLock and recounted by the
	// sweeper, so the two sides cannot lose an update.
	std::atomic<size_t> live_objects;

	// Diagnostic breakdown of the last root scan (printed under DARKS_GCSTATS).
	double root_thread_ms;
	double root_static_ms;
	double root_cp_ms;
	double root_temp_ms;
	double root_global_ms;
	double root_jni_ms;
	// Same breakdown for the root snapshot that opens a cycle, so the init
	// pause can be attributed independently of the final re-read.
	double init_root_thread_ms;
	double init_root_static_ms;
	double init_root_cp_ms;
	double init_root_temp_ms;
	double init_root_global_ms;
	double init_root_jni_ms;
	bool root_scan_initial;
	size_t root_jni_frames;
	size_t root_jni_refs;
	size_t root_jni_max_env_refs;
	size_t init_root_jni_frames;
	size_t init_root_jni_refs;
	double cms_init_setup_ms;
	double cms_init_roots_ms;
	size_t root_stacks;
	size_t root_static_fields;
	size_t root_classes;
	size_t root_cp_entries;
	size_t root_cp_strings;
	size_t root_temp_slots;
	size_t root_global_count;
	size_t root_jni_envs;

	// ---- concurrent (CMS-lite) state --------------------------------------
	bool cms_mode;
	// Set while one of the two stop-the-world phases is in progress, so the
	// marker thread stops touching the heap instead of extending the pause.
	std::atomic<bool> cms_world_stopped;
	std::atomic<bool> cms_abort_requested;
	std::atomic<bool> cms_cycle_running;
	std::atomic<bool> cms_mark_complete;
	// A threshold request that arrived while this thread already held VMLock;
	// the next allocation outside the lock starts the cycle.
	std::atomic<bool> cms_gc_deferred;
	std::atomic<unsigned long long> cms_marker_thread;
	std::atomic<size_t> cms_mark_steps;
	std::atomic<size_t> cms_mark_allocs;
	std::atomic<size_t> cms_failures;
	// Deferred dead set of the last successful cycle.  The final mark stores
	// the slot range, the sweeper walks <cms_sweep_hi and frees the slots that
	// marked[] still calls dead; live_bytes/live_objects shrink as it goes, so
	// they are exact again once the sweep finishes.  The flag is atomic so the
	// allocation path can probe it without the lock; the scan state below is
	// only touched with VMLock held.
	std::atomic<bool> cms_sweep_pending;
	size_t cms_sweep_hi;
	size_t cms_sweep_cursor;
	size_t cms_sweep_freed_bytes;
	size_t cms_sweep_freed_objects;
	size_t cms_swept_slots;
	double cms_sweep_ms;
	std::chrono::steady_clock::time_point cms_sweep_start;
	// ObjectBytes calls made while the world was stopped.  The split above
	// keeps them out of the pauses; the counter lets tests assert that.
	mutable std::atomic<size_t> cms_object_bytes_in_pause;
	// Test-only final-mark gate (see SetCmsFinalGateForTest).  Both flags stay
	// false in a normal run; the final mark then pays one atomic load.
	std::atomic<bool> cms_final_gate;
	std::atomic<bool> cms_final_gate_open;
	std::atomic<bool> cms_final_gate_waiting;
	double cms_init_ms;
	double cms_final_ms;
	double cms_mark_wall_ms;
	std::chrono::steady_clock::time_point cms_mark_start;
};

typedef ObjectHeap *lpObjectHeap;

// RAII helper: keeps one reference variable alive across allocations.
class GCRootScope
{
public:
	explicit GCRootScope(lpObjectHeap heap, LPOBJECT_REF *slot)
	{
		this->heap = heap;
		this->slot = slot;
		if (heap)
		{
			heap->AddRootSlot(slot);
		}
	}

	~GCRootScope()
	{
		if (heap)
		{
			heap->RemoveRootSlot(slot);
		}
	}

private:
	GCRootScope(const GCRootScope &);
	GCRootScope &operator=(const GCRootScope &);

	lpObjectHeap heap;
	LPOBJECT_REF *slot;
};

// RAII helper: keeps a set of reference variables alive across allocations.
class GCRootSet
{
public:
	explicit GCRootSet(lpObjectHeap heap)
	{
		this->heap = heap;
	}

	~GCRootSet()
	{
		for (size_t i = 0; i < slots.size(); i++)
		{
			if (heap)
			{
				heap->RemoveRootSlot(slots[i]);
			}
		}
	}

	void Add(LPOBJECT_REF *slot)
	{
		slots.push_back(slot);
		if (heap)
		{
			heap->AddRootSlot(slot);
		}
	}

private:
	GCRootSet(const GCRootSet &);
	GCRootSet &operator=(const GCRootSet &);

	lpObjectHeap heap;
	std::vector<LPOBJECT_REF *> slots;
};

// RAII helper: defers automatic collection while native code runs.
class GCNativeScope
{
public:
	explicit GCNativeScope(lpObjectHeap heap)
	{
		this->heap = heap;
		if (heap)
		{
			heap->PushNoGc();
		}
	}

	~GCNativeScope()
	{
		if (heap)
		{
			heap->PopNoGc();
		}
	}

private:
	GCNativeScope(const GCNativeScope &);
	GCNativeScope &operator=(const GCNativeScope &);

	lpObjectHeap heap;
};
