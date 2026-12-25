// Stands in front of libnvidia-encode.so.1 for FFmpeg, which cannot ask for constrained pictures. NVIDIA's header wants
// two switches: enableConstrainedEncoding for the session and constrainedFrame for each picture. FFmpeg sets only the
// first, and then nothing changes. This forwards everything and, where CONSTRAIN is 1, sets both, with filtering across
// slices off as well; where it is 0, that filter alone. It always turns off the picture timing that FFmpeg asks for and
// the frame loop's sink does not.
// Built as libnvidia-encode.so.1 in a folder that LD_LIBRARY_PATH names first. REAL_NVENC is the driver's library.
// HEVC only. For test data only.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <ffnvcodec/nvEncodeAPI.h>

static NV_ENCODE_API_FUNCTION_LIST real;

static void* driver(const char* name) {
  static void* library;
  if (!library) library = dlopen(getenv("REAL_NVENC"), RTLD_NOW | RTLD_LOCAL);
  void* f = library ? dlsym(library, name) : NULL;
  if (!f) fprintf(stderr, "constrain: no %s in the driver's library\n", name);
  return f;
}

static NVENCSTATUS NVENCAPI initialize(void* encoder, NV_ENC_INITIALIZE_PARAMS* p) {
  if (p->encodeConfig) {
    NV_ENC_CONFIG_HEVC* h = &p->encodeConfig->encodeCodecConfig.hevcConfig;
    h->outputBufferingPeriodSEI = h->outputPictureTimingSEI = 0;
    if (getenv("CONSTRAIN")) h->disableDeblockAcrossSliceBoundary = 1, h->enableConstrainedEncoding = *getenv("CONSTRAIN") == '1';
  }
  return real.nvEncInitializeEncoder(encoder, p);
}

static NVENCSTATUS NVENCAPI encode(void* encoder, NV_ENC_PIC_PARAMS* p) {
  if (getenv("CONSTRAIN") && *getenv("CONSTRAIN") == '1' && !(p->encodePicFlags & NV_ENC_PIC_FLAG_EOS)) p->codecPicParams.hevcPicParams.constrainedFrame = 1;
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
