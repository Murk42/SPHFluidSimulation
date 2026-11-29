#pragma once

namespace SPH
{
	void PrintOpenCLError(cl_int code);
	bool CheckOpenCLError(cl_int code);

	bool CheckExtensions(cl_device_id device, const Set<String>& requiredExtensions);
	void PrintDeviceInfo(cl_device_id device, WriteStream& stream);
	void PrintKernelInfo(cl_kernel kernel, cl_device_id device, WriteStream& stream);
	void GetDeviceVersion(cl_device_id device, uint& major, uint& minor);

	
}

#define CL_CALL(x, r) { cl_int ret; if ((ret = x) != CL_SUCCESS) { ::SPH::PrintOpenCLError(ret); return r; } }
#define CL_CHECK_RET(x, r) { cl_int ret = CL_SUCCESS; x; if (ret != CL_SUCCESS) { ::SPH::PrintOpenCLError(ret); return r; } }
#define CL_CHECK(r) if (ret != CL_SUCCESS) { ::SPH::PrintOpenCLError(ret); return r; } else { }
#define CL_CHECK_RET_VALUE(r) ::SPH::CheckOpenCLError(r)