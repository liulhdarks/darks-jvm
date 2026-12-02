#pragma once

#include "vm/types.h"
#include "vm/executor/jfield.h"
#include "vm/executor/jmethod.h"
#include "vm/classfiles/constant.h"
#include "vm/executor/attributes.h"
#include "vm/executor/descriptor.h"
#include "vm/classfiles/classloader.h"
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
using namespace std;

class JVM_API Class : public CommonAttributes
{
public:
	ConstantPool *const_pool;
	lpClassLoader classloader;
	U2 accFlag;
	lpClassConstant thisClass;
	lpClassConstant superClass;
	lpClassConstant *interfaces;
	U2 interfaceCount;

	U2 fieldCount;
	U2 methodCount;
	lpField *fields;
	map<string, lpField> fields_map;
	lpMethod *methods;
	lpMethod mainMethod;
	lpMethod clinitMethod;

	lpSourceFile source_file;
	lpInnerClasses inner_classes;
	lpBootstrapMethods bootstrap_methods;
	ClassType class_type;
	lpClass super_class;
	// Resolved direct superinterfaces, in declaration order.  Field
	// resolution (JVMS 5.4.3.2) searches these before the superclass.
	std::vector<lpClass> interface_classes;
	// For CT_ARRAY classes: the element class, resolved once on first use.
	// Array classes are immutable, so publishing it keeps the array-store type
	// check off the VMLock path after the first store.
	std::atomic<lpClass> component_class;
	// Element representation of a CT_ARRAY class, derived from its class name
	// once (0 = not derived yet).  Array allocation calls this for every
	// array, and parsing the descriptor allocates a string each time.
	mutable std::atomic<int> array_element_type;
	// Array classes for the primitive newarray opcodes (atype 4..11), resolved
	// through this class's loader on first use.  newarray runs for every
	// primitive array creation, and the loader lookup took the class lock.
	mutable std::atomic<lpClass> primitive_array_cache[8];

	// Class file version (major 45..55 supported; 52 == Java 8, 55 == Java 11).
	U2 major_version;
	U2 minor_version;

	// Nestmate linkage (Java 11).  nest_host is the internal name of the host
	// class (empty when the class is its own host); nest_members lists the
	// internal names declared by a NestMembers attribute.
	string nest_host;
	vector<string> nest_members;
	// JVMS 5.5 initialization state.  The claiming thread publishes
	// CLASS_INITIALIZING (with its token in initialization_owner) before it
	// runs <clinit>; other threads park until the state becomes CLASS_INITIALIZED
	// or CLASS_ERRONEOUS.  An erroneous class never retries <clinit>.
	enum InitializationState
	{
		CLASS_UNINITIALIZED = 0,
		CLASS_INITIALIZING,
		CLASS_INITIALIZED,
		CLASS_ERRONEOUS
	};
	std::atomic<int> initialization_state;
	// Identity of the thread running <clinit>: (coroutine id << 1) | 1, or an
	// OS thread hash with the low bit clear when no coroutine is attached.
	// Used to recognize a recursive initialization request by the same thread.
	std::atomic<uint64_t> initialization_owner;
	// Waits by non-coroutine threads (JNI embedding) for the state transition.
	std::mutex initialization_wait_mutex;
	std::condition_variable initialization_wait_cv;

	// Instance field layout: instance fields of the superclass chain occupy
	// slots [0, instance_field_total).  Fields declared by this class start at
	// instance_field_base, so a subclass field that hides a superclass field
	// still gets distinct storage.
	int instance_field_base;
	int instance_field_total;
	bool instance_layout_ready;

public:
	Class();

	Class(ClassType class_type);

	~Class();

public:

	bool LoadSuperClass();
	// may_park lets getstatic/putstatic/ldc park (and retry the bytecode)
	// instead of blocking the carrier inside initialize().  Other callers keep
	// the blocking form.
	bool initialize(bool load_super = true, bool may_park = false);
	// A synthetic class (annotation proxy) is created fully formed and has no
	// <clinit>; mark it initialized so active uses do not re-run resolution.
	void MarkInitialized()
	{
		initialization_state.store(CLASS_INITIALIZED, std::memory_order_release);
	}
	bool FindMethod(LPSTR method_name, lpMethod& method);
	bool FindMethodByParams(LPCSTR name, LPCSTR params, lpMethod& method);

	// Assigns Field::slot for every instance field in the superclass chain
	// and returns the total number of instance slots for objects of this
	// class.  Idempotent; safe to call before the class is initialised.
	int EnsureInstanceLayout();

	void StoreField(LPSTR field_name, lpField field)
	{
		fields_map[string(field_name)] = field;
	}

	// DT_* of the element this array class stores.  One-dimensional
	// primitive arrays report their primitive type, everything else (object
	// arrays and arrays of arrays) reports DT_REF.
	DATA_TYPE ArrayElementType();

	bool isInterface()
	{
		return (accFlag & ACC_INTERFACE) != 0;
	}

	bool isEnum()
	{
		return (accFlag & ACC_ENUM) != 0;
	}

	bool isAnnotation()
	{
		return (accFlag & ACC_ANNOTATION) != 0;
	}

	bool isClass()
	{
		return !isInterface() && !isEnum() && !isAnnotation();
	}
};
