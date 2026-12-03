#include "stdafx.h"
#include "jmethod.h"
#include "descriptor.h"

#include <string>

Method::Method()
{
	methodName = NULL;
	methodDesc = NULL;
	code_attr = NULL;
	exception_attr = NULL;
	jni_method_name = NULL;
	fullName = NULL;
	clazz = NULL;
	attrCount = 0;
	accFlag = 0;
	jit_state.store(0);
	jit_hit_count.store(0);
	jit_program.store(NULL);
	llvm_state.store(0);
	llvm_hit_count.store(0);
	llvm_program.store(NULL);
	inline_kind.store(0);
	inline_cp.store(0);
	entry_kind.store(-1);
	registered_native.store(NULL);
	native_binding.store(NULL);
	descriptor.store(NULL);
}

Method::~Method()
{
	if (code_attr)
	{
		// Single object, not an array.
		delete code_attr;
		code_attr = NULL;
	}
	if (exception_attr)
	{
		delete exception_attr;
		exception_attr = NULL;
	}
	if (jni_method_name)
	{
		delete[] jni_method_name;
		jni_method_name = NULL;
	}
	if (fullName)
	{
		delete[] fullName;
		fullName = NULL;
	}
	delete descriptor.load();
	descriptor.store(NULL);
	methodName = NULL;
	methodDesc = NULL;
}

// Builds the standard JNI symbol name (JNI naming convention, no byte-size
// suffix: the original appended "@<bytes>" to support the x86 `push`-based
// calling convention).
LPSTR Method::GetJniName()
{
	if (!jni_method_name)
	{
		if (!clazz || !clazz->thisClass || !methodName)
		{
			return NULL;
		}
		std::string name = clazz->thisClass->GetName();
		for (size_t i = 0; i < name.size(); i++)
		{
			char c = name[i];
			if (c == '/')
			{
				name[i] = '_';
			}
			else if (c == '_')
			{
				name.replace(i, 1, "_1");
				i += 1;
			}
			else if (c == ';')
			{
				name.replace(i, 1, "_2");
				i += 1;
			}
			else if (c == '[')
			{
				name.replace(i, 1, "_3");
				i += 1;
			}
		}

		std::string prefix = "Java_" + name + "_";
		std::string method = methodName->GetName() ? methodName->GetName() : "";
		size_t offset = 0;
		while ((offset = method.find('_', offset)) != std::string::npos)
		{
			method.replace(offset, 1, "_1");
			offset += 2;
		}
		std::string full = prefix + method;
		jni_method_name = new char[full.size() + 1];
		memcpy(jni_method_name, full.c_str(), full.size() + 1);
	}
	return jni_method_name;
}

const MethodDescriptor *Method::GetDescriptor()
{
	MethodDescriptor *cached = descriptor.load(std::memory_order_acquire);
	if (cached)
	{
		return cached;
	}
	if (!methodDesc)
	{
		return NULL;
	}
	MethodDescriptor *fresh = new MethodDescriptor();
	fresh->arg_slots = 0;
	if (!parse_method_desc_type(methodDesc->GetName(), fresh->arg_types,
	                            fresh->result_desc))
	{
		delete fresh;
		return NULL;
	}
	int local_offset = 0;
	for (size_t i = 0; i < fresh->arg_types.size(); i++)
	{
		const TypeDesc &arg = fresh->arg_types[i];
		int width = 1;
		if (!arg.check_array &&
		    (arg.data_type == DT_LONG || arg.data_type == DT_DOUBLE))
		{
			width = 2;
		}
		MethodDescriptor::ArgSlot entry;
		entry.offset = local_offset;
		entry.width = width;
		fresh->arg_layout.push_back(entry);
		local_offset += width;
	}
	fresh->arg_slots = local_offset;
	MethodDescriptor *expected = NULL;
	if (!descriptor.compare_exchange_strong(expected, fresh,
	                                        std::memory_order_release,
	                                        std::memory_order_acquire))
	{
		delete fresh;
		return expected;
	}
	return fresh;
}
