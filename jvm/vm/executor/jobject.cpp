#include "stdafx.h"
#include "jobject.h"
#include "jni/jni.h"
#include "gc/gcbarrier.h"
#include "context.h"
#include "objectheap.h"

void JObject::DeleteArray()
{
	if (!array_var)
	{
		return;
	}
	// Deleting through a void* is undefined behaviour, so dispatch on the
	// element type. Every allocation below uses new[], so use delete[].
	switch (array_data_type)
	{
	case DT_INT:
		delete[] static_cast<jint*>(array_var);
		break;
	case DT_SHORT:
		delete[] static_cast<jshort*>(array_var);
		break;
	case DT_CHAR:
		delete[] static_cast<jchar*>(array_var);
		break;
	case DT_BYTE:
	case DT_BOOL:
		delete[] static_cast<jbyte*>(array_var);
		break;
	case DT_LONG:
		delete[] static_cast<jlong*>(array_var);
		break;
	case DT_FLOAT:
		delete[] static_cast<jfloat*>(array_var);
		break;
	case DT_DOUBLE:
		delete[] static_cast<jdouble*>(array_var);
		break;
	case DT_ARRAY:
	case DT_REF:
		delete[] static_cast<jobject*>(array_var);
		break;
	default:
		break;
	}
	array_var = NULL;
}

JObject::~JObject()
{
	// Values are owned exactly once, through owned_values.  Both the name map
	// and the slot vector may alias the same FieldValue, so deleting through
	// either of them would double free.
	for (size_t i = 0; i < owned_values.size(); i++)
	{
		delete owned_values[i];
	}
	owned_values.clear();
	varants.clear();
	instance_slots.clear();
	obj_class = NULL;
	DeleteArray();
}

bool JObject::newInstance(lpClass obj_class)
{
	this->obj_class = obj_class;
	if (!obj_class)
	{
		return false;
	}
	// Instance fields are inherited: an object layout contains the fields of
	// the whole superclass chain (matching the JVM). Without this, subclass
	// constructors cannot initialise Throwable.detailMessage or any other
	// inherited field.
	int total = obj_class->EnsureInstanceLayout();
	instance_slots.assign(total > 0 ? total : 0, (lpFieldValue)NULL);
	// One value per instance field: size the owner list once instead of
	// reallocating it for every field (objects are created in the millions).
	owned_values.reserve(total > 0 ? static_cast<size_t>(total) : 0);
	for (lpClass c = obj_class; c; c = c->super_class)
	{
		for (int i = 0; i < c->fieldCount; i++)
		{
			lpField field = c->fields[i];
			if (!field)
			{
				continue;
			}
			if ((field->accFlag & ACF_STATIC) != 0)
			{
				continue;
			}
			lpFieldValue fv = new FieldValue(field);
			fv->initialize();
			owned_values.push_back(fv);
			if (field->slot >= 0 && static_cast<size_t>(field->slot) < instance_slots.size())
			{
				instance_slots[field->slot] = fv;
			}
			// Keep the historical name-keyed entry for code that looks fields
			// up by "<name>:<descriptor>" (the JNI/reflection paths use Field
			// identity directly).
			varants[string(field->GetSimpleName())] = fv;
		}
	}

	return true;
}

void JObject::AdoptFieldValue(const string &key, lpFieldValue value)
{
	if (!value)
	{
		return;
	}
	const bool new_name = varants.find(key) == varants.end();
	owned_values.push_back(value);
	varants[key] = value;
	if (new_name && VMContext::object_heap)
	{
		// ObjectBytes counts one entry per name, so an object that gains a
		// name after registration grows; keep the live size in step.
		VMContext::object_heap->AccountFieldGrowth(ObjectHeap::FieldEntryBytes());
	}
}

bool JObject::newArrayInstance(DATA_TYPE data_type, int size)
{
	if (size < 0)
	{
		return false;
	}
	DeleteArray();
	this->array_data_type = data_type;
	this->array_length = size;
	int alloc = size > 0 ? size : 1;
	switch (data_type)
	{
	case DT_INT:
		array_var = (JArray) (new jint[alloc]);
		memset(array_var, 0 , sizeof(jint) * alloc);
		break;
	case DT_SHORT:
		array_var = (JArray) (new jshort[alloc]);
		memset(array_var, 0 , sizeof(jshort) * alloc);
		break;
	case DT_CHAR:
		array_var = (JArray) (new jchar[alloc]);
		memset(array_var, 0 , sizeof(jchar) * alloc);
		break;
	case DT_BYTE:
		array_var = (JArray) (new jbyte[alloc]);
		memset(array_var, 0 , sizeof(jbyte) * alloc);
		break;
	case DT_LONG:
		array_var = (JArray) (new jlong[alloc]);
		memset(array_var, 0 , sizeof(jlong) * alloc);
		break;
	case DT_FLOAT:
		array_var = (JArray) (new jfloat[alloc]);
		memset(array_var, 0 , sizeof(jfloat) * alloc);
		break;
	case DT_DOUBLE:
		array_var = (JArray) (new jdouble[alloc]);
		memset(array_var, 0 , sizeof(jdouble) * alloc);
		break;
	case DT_BOOL:
		array_var = (JArray) (new jboolean[alloc]);
		memset(array_var, 0 , sizeof(jboolean) * alloc);
		break;
	case DT_ARRAY:
	case DT_REF:
		array_var = (JArray) (new jobject[alloc]);
		memset(array_var, 0 , sizeof(jobject) * alloc);
		break;
	default:
		return false;
	}
	if (!array_var)
	{
		return false;
	}
	return true;
}

void JObject::SetData(DATA_TYPE data_type, LPVOID data, int size)
{
	DeleteArray();
	this->array_data_type = data_type;
	this->array_length = size;
	this->array_var = (JArray)data;
}

void JObject::SetArrayIndex(int index, Slot &slot)
{
	if (!array_var || index < 0 || index >= array_length)
	{
		throw new VMExecutorException((LPSTR)"Array index out of bounds.");
	}
	switch (array_data_type)
	{
	case DT_INT:
		((jint*)array_var)[index] = slot.iValue;
		break;
	case DT_SHORT:
		((jshort*)array_var)[index] = slot.sValue;
		break;
	case DT_CHAR:
		((jchar*)array_var)[index] = slot.cValue;
		break;
	case DT_BYTE:
		((jbyte*)array_var)[index] = slot.bValue;
		break;
	case DT_LONG:
		((jlong*)array_var)[index] = slot.lValue;
		break;
	case DT_FLOAT:
		((jfloat*)array_var)[index] = slot.fValue;
		break;
	case DT_DOUBLE:
		((jdouble*)array_var)[index] = slot.dValue;
		break;
	case DT_BOOL:
		((jboolean*)array_var)[index] = slot.blValue;
		break;
	case DT_ARRAY:
	case DT_REF:
		{
			jobject *elements = static_cast<jobject *>(array_var);
			LPOBJECT_REF old_ref = reinterpret_cast<LPOBJECT_REF>(elements[index]);
			elements[index] = reinterpret_cast<jobject>(slot.heapPtr);
			GCBarrierWrite(old_ref, slot.heapPtr, GCBarrier::ARRAY);
		}
		break;
	default:
		break;
	}
}

lpFieldValue JObject::GetFieldValue(lpField field)
{
	if (!field)
	{
		return NULL;
	}
	if (field->slot >= 0 && static_cast<size_t>(field->slot) < instance_slots.size())
	{
		return instance_slots[field->slot];
	}
	if (!field->simple_name)
	{
		field->GetSimpleName();
	}
	FIELD_MAP::iterator it = varants.find(string(field->simple_name));
	if (it == varants.end())
	{
		return NULL;
	}
	return it->second;
}
