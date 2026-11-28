#pragma once

#include "exec_common.h"
#include "jclass.h"
#include <map>
#include "descriptor.h"
using namespace std;

typedef map<string, lpFieldValue> FIELD_MAP;

class JObject
{

public:
	// VM-synthetic entries only ("$lambda:id", "$cap0", "ann:...").  Real
	// instance fields live in instance_slots and are resolved by slot, so an
	// object does not pay for a name entry per field.  It does not own the
	// values.
	FIELD_MAP varants;
	// Slot-indexed instance field storage; a hidden superclass field keeps
	// its own slot.  Not owning either; ownership is in owned_values.
	vector<lpFieldValue> instance_slots;
	vector<lpFieldValue> owned_values;
	lpClass obj_class;
	OBJECT_REF index;

	// Set when AdoptFieldValue publishes a VM-synthetic entry that the
	// dispatch hot path probes.  Lets a virtual call skip the name map for
	// ordinary receivers.
	enum
	{
		SF_LAMBDA_ID = 1,
		SF_PROXY_HANDLER = 2
	};
	unsigned char synth_flags;

	bool HasLambdaId() const
	{
		return (synth_flags & SF_LAMBDA_ID) != 0;
	}

	bool HasProxyHandler() const
	{
		return (synth_flags & SF_PROXY_HANDLER) != 0;
	}

	JArray array_var;
	int array_length;
	DATA_TYPE array_data_type;

private:
	void DeleteArray();

public:
	JObject()
	{
		obj_class = NULL;
		array_length = 0;
		array_var = NULL;
		array_data_type = DT_VOID;
		index = 0;
		synth_flags = 0;
	}

	JObject(lpClass obj_class)
	{
		this->obj_class = obj_class;
		array_length = 0;
		array_var = NULL;
		array_data_type = DT_VOID;
		index = 0;
		synth_flags = 0;
	}

	~JObject();

	lpFieldValue GetFieldValue(lpField field);

	// Takes ownership of a FieldValue created for a VM-synthetic entry and
	// publishes it in the name map.
	void AdoptFieldValue(const string &key, lpFieldValue value);

	// Resolves "name:descriptor" through the class layout first and falls
	// back to the synthetic entries.
	lpFieldValue GetFieldValueByName(const char *key);

	lpFieldValue GetFieldValueByName(const string &key)
	{
		return GetFieldValueByName(key.c_str());
	}

	// Writes an instance field found by "name:descriptor".  Reference writes
	// go through the GC barrier.
	bool SetFieldValueByName(const char *key, const Slot &slot, bool is_reference);

	bool newInstance()
	{
		return newInstance(obj_class);
	}

	bool newInstance(lpClass obj_class);

	bool newArrayInstance(DATA_TYPE data_type, int size);

	// Takes ownership of a buffer allocated with new[].
	void SetData(DATA_TYPE data_type, LPVOID data, int size);

	void SetArrayIndex(int index, Slot &slot);
};
