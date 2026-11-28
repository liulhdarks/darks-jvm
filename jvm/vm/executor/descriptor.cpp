#include "stdafx.h"
#include "descriptor.h"

namespace {

// Number of parameter types in a method descriptor.  Walks the bytes without
// building anything: the caller only needs it to size the result vector once
// instead of growing it per argument on every dispatch.
int CountMethodArgs(LPCSTR desc)
{
	if (!desc)
	{
		return 0;
	}
	const char *p = strchr(desc, '(');
	if (!p)
	{
		return 0;
	}
	int count = 0;
	for (++p; *p && *p != ')'; count++)
	{
		while (*p == '[')
		{
			p++;
		}
		if (*p == 'L')
		{
			while (*p && *p != ';' && *p != ')')
			{
				p++;
			}
			if (*p == ';')
			{
				p++;
			}
		}
		else if (*p)
		{
			p++;
		}
	}
	return count;
}

} // namespace

bool parse_method_desc_type(LPCSTR desc, vector<TypeDesc> &type_desc, 
					TypeDesc &result_desc)
{
	if (!desc)
	{
		return false;
	}
	if (type_desc.capacity() == 0)
	{
		type_desc.reserve(CountMethodArgs(desc));
	}
	result_desc.reset();
	int len = static_cast<int>(strlen(desc));
	int index = 0;
	while (index < len)
	{
		char ch = desc[index++];
		if (ch == '(' || ch == ' ')continue;
		if (ch == ')')
		{
			parse_desc_type(desc, result_desc, len, index);
			return true;
		}
		index--;
		TypeDesc tdesc;
		index = parse_desc_type(desc, tdesc, len, index);
		type_desc.push_back(tdesc);
	}
	return true;
}

int parse_desc_type(LPCSTR desc, TypeDesc &type_desc, int len, int offset)
{
	type_desc.reset();
	int index = offset;
	while (index < len)
	{
		char ch = desc[index++];
		if (ch == '(' || ch == ' ')continue;
		if (ch == ')')
		{
			break;
		}
		type_desc.data_type = parse_data_type(ch);
		if (type_desc.data_type == DT_ARRAY)
		{
			type_desc.check_array = true;
			type_desc.array_level++;
		}
		else if (type_desc.data_type == DT_REF)
		{
			// Size the name once from the bytes that remain instead of growing
			// the string per character.
			int start = index;
			while (index < len && desc[index] != ';' && desc[index] != ')')
			{
				index++;
			}
			type_desc.class_name.assign(desc + start, static_cast<size_t>(index - start));
			if (index < len)
			{
				ch = desc[index++];
			}
			break;
		}
		else
		{
			break;
		}
	}
	return index;
}

DATA_TYPE parse_data_type(char ch_type)
{
	switch(ch_type)
	{
	case 'B':
		return DT_BYTE;
	case 'C':
		return DT_CHAR;
	case 'D':
		return DT_DOUBLE;
	case 'F':
		return DT_FLOAT;
	case 'I':
		return DT_INT;
	case 'J':
		return DT_LONG;
	case 'S':
		return DT_SHORT;
	case 'Z':
		return DT_BOOL;
	case 'V':
		return DT_VOID;
	case 'L':
		return DT_REF;
	case '[':
		return DT_ARRAY;
	default:
		return DT_VOID;
	}
}
