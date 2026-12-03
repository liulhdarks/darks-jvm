#pragma once

#include "vm/types.h"
#include <map>
#include <string>
#include <vector>
#include "jclass.h"
#include "jmethod.h"
using namespace std;

class MethodArea
{

public:
	//class_full_name@method_name:method_params
	static map<string, lpMethod> methods_map;

	static map<string, lpFieldValue> static_field_map;
	
	static void AddMethod(lpClass clazz, lpMethod &method);

	static lpMethod GetMethod(LPSTR method_name);

	static lpMethod GetMethod(lpClass clazz, LPSTR method_name);

	// Drops every declared-method index entry owned by clazz.  Used when a
	// class is discarded after a linking failure so the table cannot keep
	// pointers to freed Method objects.
	static void RemoveMethodsOf(lpClass clazz);

	static void AddStaticField(LPSTR field_full_name, lpFieldValue fv);

	static lpFieldValue GetStaticField(LPSTR field_full_name);

	// Detaches one static field.  Used by the GC tests for their synthetic
	// field, which no FieldRefConstant can name; only caches that already
	// hold this exact value are dropped, so the rest of the class state
	// stays resolved.
	static void RemoveStaticField(LPSTR field_full_name);

	// Releases every stored static FieldValue (used by the GC tests so
	// that ASan sees no new leaks).  The values are retired rather than
	// freed: a FieldRefConstant may have published the pointer to another
	// thread, so ReleaseRetiredStaticFields() frees them once no thread can
	// run any more.
	static void ClearStaticFields();

	// Frees the FieldValues cleared or replaced while caches may still
	// have named them.  Called from VMContext::destroy(), when the VM has
	// stopped and no GetStatic can be in flight.
	static void ReleaseRetiredStaticFields();

private:
	// Drops every interpreter cache that names a static FieldValue.  The
	// FieldRefConstant cache is the only other reference to the storage in
	// static_field_map, so it has to go before that storage is released.
	// Callers must hold VMLock.
	static void InvalidateStaticFieldCaches();
	static void InvalidateStaticFieldCachesFor(lpFieldValue only);

	static vector<lpFieldValue> retired_static_fields;
};