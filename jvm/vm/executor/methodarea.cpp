#include "stdafx.h"
#include "methodarea.h"
#include "vmmutex.h"
#include "context.h"

map<string, lpMethod> MethodArea::methods_map;
map<string, lpFieldValue> MethodArea::static_field_map;
vector<lpFieldValue> MethodArea::retired_static_fields;

void MethodArea::AddMethod(lpClass clazz, lpMethod &method)
{
	VMLock lk;
	// Method descriptors have no bounded length (ByteBuddy and other code
	// generators emit constructors with long parameter lists), so the key is
	// built without a fixed-size buffer.
	string full_name(clazz->thisClass->GetName());
	full_name += ".";
	full_name += method->methodName->bytes;
	full_name += ":";
	full_name += method->methodDesc->bytes;
	methods_map[full_name] = method;
}

lpMethod MethodArea::GetMethod(LPSTR method_name)
{
	VMLock lk;
	return methods_map[string(method_name)];
}

void MethodArea::AddStaticField(LPSTR field_full_name, lpFieldValue fv)
{
	VMLock lk;
	// A second creator can publish a different FieldValue for the same key;
	// the loser is released here.
	string key(field_full_name);
	map<string, lpFieldValue>::iterator it = static_field_map.find(key);
	const bool existed = (it != static_field_map.end());
	// GetStaticField inserts a NULL entry, so an existing key may still be
	// waiting for its first value.
	const bool registered =
		existed && it->second && it->second == fv;
	const bool replaced =
		existed && it->second && it->second != fv;
	if (replaced)
	{
		// A FieldRefConstant may already cache the replaced storage, so drop
		// exactly that pointer before it is published elsewhere.
		lpFieldValue retired = it->second;
		retired_static_fields.push_back(retired);
		InvalidateStaticFieldCachesFor(retired);
	}
	static_field_map[key] = fv;
	if (VMContext::object_heap)
	{
		if (replaced)
		{
			// The freed FieldValue owned a slot the root cache still names.
			VMContext::object_heap->InvalidateStaticRootSlots();
		}
		else if (!registered)
		{
			VMContext::object_heap->RegisterStaticRootSlot(fv);
		}
	}
}

lpFieldValue MethodArea::GetStaticField(LPSTR field_full_name)
{
	VMLock lk;
	return static_field_map[string(field_full_name)];
}

void MethodArea::ClearStaticFields()
{
	VMLock lk;
	map<string, lpFieldValue>::iterator it = static_field_map.begin();
	for (; it != static_field_map.end(); ++it)
	{
		if (it->second)
		{
			// Retire instead of freeing: a FieldRefConstant may have published
			// the pointer to a GetStatic that is about to copy the value.
			retired_static_fields.push_back(it->second);
			it->second = NULL;
		}
	}
	static_field_map.clear();
	InvalidateStaticFieldCaches();
	if (VMContext::object_heap)
	{
		VMContext::object_heap->InvalidateStaticRootSlots();
	}
}

void MethodArea::RemoveStaticField(LPSTR field_full_name)
{
	VMLock lk;
	map<string, lpFieldValue>::iterator it = static_field_map.find(string(field_full_name));
	if (it == static_field_map.end())
	{
		return;
	}
	lpFieldValue removed = it->second;
	if (removed)
	{
		retired_static_fields.push_back(removed);
	}
	static_field_map.erase(it);
	InvalidateStaticFieldCachesFor(removed);
	if (VMContext::object_heap)
	{
		VMContext::object_heap->InvalidateStaticRootSlots();
	}
}

void MethodArea::InvalidateStaticFieldCaches()
{
	InvalidateStaticFieldCachesFor(NULL);
}

namespace {

// Clears the FieldRefConstant caches that name a static FieldValue.  A NULL
// "only" drops every cache, which a full clear needs; a specific value only
// drops the entries that resolved it.
void InvalidateStaticFieldCachesForImpl(lpFieldValue only)
{
	// Every FieldRefConstant that resolved a static field caches the
	// FieldValue it found.  static_field_map is not the only owner, so a clear
	// or a replacement has to walk the constant pools and drop those
	// pointers; otherwise the next GetStatic dereferences freed storage.
	// The caller holds VMLock, which keeps class metadata stable here.
	const vector<ClassLoader *> &loaders = DarksVM_AllClassLoaders();
	for (size_t l = 0; l < loaders.size(); l++)
	{
		ClassLoader *loader = loaders[l];
		if (!loader)
		{
			continue;
		}
		const map<string, lpClass> &classes = loader->GetClasses();
		for (map<string, lpClass>::const_iterator it = classes.begin();
		     it != classes.end(); ++it)
		{
			lpClass clazz = it->second;
			if (!clazz || !clazz->const_pool)
			{
				continue;
			}
			const int size = clazz->const_pool->size();
			for (int i = 1; i <= size; i++)
			{
				lpConstant constant = clazz->const_pool->GetConstant(i);
				if (!constant || constant->tag != FIELDREF_CONSTANT)
				{
					continue;
				}
				FieldRefConstant *frc = static_cast<FieldRefConstant *>(constant);
				if (!only)
				{
					frc->resolved_static_value.store(NULL, std::memory_order_release);
					continue;
				}
				lpFieldValue cached =
					frc->resolved_static_value.load(std::memory_order_acquire);
				if (cached == only)
				{
					frc->resolved_static_value.store(NULL, std::memory_order_release);
				}
			}
		}
	}
}

} // namespace

void MethodArea::InvalidateStaticFieldCachesFor(lpFieldValue only)
{
	InvalidateStaticFieldCachesForImpl(only);
}

void MethodArea::ReleaseRetiredStaticFields()
{
	VMLock lk;
	for (size_t i = 0; i < retired_static_fields.size(); i++)
	{
		delete retired_static_fields[i];
	}
	retired_static_fields.clear();
}

lpMethod MethodArea::GetMethod(lpClass clazz, LPSTR method_name)
{
	VMLock lk;
	if (!clazz || !clazz->thisClass || !clazz->thisClass->GetName())
	{
		return NULL;
	}
	string full_name(clazz->thisClass->GetName());
	full_name += ".";
	full_name += method_name;
	return methods_map[full_name];
}

void MethodArea::RemoveMethodsOf(lpClass clazz)
{
	if (!clazz || !clazz->thisClass || !clazz->thisClass->GetName())
	{
		return;
	}
	string prefix(clazz->thisClass->GetName());
	prefix += ".";
	VMLock lk;
	for (map<string, lpMethod>::iterator it = methods_map.begin();
	     it != methods_map.end();)
	{
		bool owned = it->second && it->second->clazz == clazz;
		bool keyed = it->first.compare(0, prefix.size(), prefix) == 0;
		if (owned || keyed)
		{
			methods_map.erase(it++);
		}
		else
		{
			++it;
		}
	}
}
