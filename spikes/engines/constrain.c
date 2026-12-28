// Stands in front of libnvidia-encode.so.1 for a program that cannot ask for constrained pictures. NVIDIA's header wants
// two switches: enableConstrainedEncoding for the session and constrainedFrame for each picture. FFmpeg sets only the
// first, and then nothing changes. This forwards everything and sets both, with filtering across slices off as well.
// Built as libnvidia-encode.so.1 in a folder that LD_LIBRARY_PATH names first. BAND_REAL_NVENC is the driver's library.
// HEVC only. Test use only.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <ffnvcodec/nvEncodeAPI.h>

static NV_ENCODE_API_FUNCTION_LIST real;
static unsigned long pictures;

static void* driver(const char* name) {
  static void* library;
  if (!library) library = dlopen(getenv("BAND_REAL_NVENC"), RTLD_NOW | RTLD_LOCAL);
  void* f = library ? dlsym(library, name) : NULL;
  if (!f) fprintf(stderr, "constrain: no %s in the driver's library\n", name);
  return f;
}

static NVENCSTATUS NVENCAPI initialize(void* encoder, NV_ENC_INITIALIZE_PARAMS* p) {
  if (p->encodeConfig) {
    p->encodeConfig->encodeCodecConfig.hevcConfig.enableConstrainedEncoding = 1;
    p->encodeConfig->encodeCodecConfig.hevcConfig.disableDeblockAcrossSliceBoundary = 1;
  }
  return real.nvEncInitializeEncoder(encoder, p);
}

static NVENCSTATUS NVENCAPI encode(void* encoder, NV_ENC_PIC_PARAMS* p) {
  if (!(p->encodePicFlags & NV_ENC_PIC_FLAG_EOS)) {
    p->codecPicParams.hevcPicParams.constrainedFrame = 1;
    if (!pictures++) fprintf(stderr, "constrain: asking for constrained pictures\n");
  }
  return real.nvEncEncodePicture(encoder, p);
}

NVENCSTATUS NVENCAPI NvEncodeAPIGetMaxSupportedVersion(uint32_t* version) {
  NVENCSTATUS(NVENCAPI * f)(uint32_t*) = driver("NvEncodeAPIGetMaxSupportedVersion");
  return f ? f(version) : NV_ENC_ERR_NO_ENCODE_DEVICE;
}

NVENCSTATUS NVENCAPI NvEncodeAPICreateInstance(NV_ENCODE_API_FUNCTION_LIST* list) {
  NVENCSTATUS(NVENCAPI * f)(NV_ENCODE_API_FUNCTION_LIST*) = driver("NvEncodeAPICreateInstance");
  if (!f) return NV_ENC_ERR_NO_ENCODE_DEVICE;
  const NVENCSTATUS status = f(list);
  if (status == NV_ENC_SUCCESS) {
    real = *list;
    list->nvEncInitializeEncoder = initialize;
    list->nvEncEncodePicture = encode;
  }
  return status;
}
