#pragma once

#include <stdint.h>

#if defined(_WIN32) && defined(RAWDECODE_C_BUILD)
#define RAWDECODE_C_API __declspec(dllexport)
#elif defined(_WIN32)
#define RAWDECODE_C_API __declspec(dllimport)
#else
#define RAWDECODE_C_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rawdecode_file rawdecode_file;

typedef struct rawdecode_info
{
    char make[64];
    char model[64];
    int32_t width;
    int32_t height;
    int32_t orientation;
    int32_t crop[4];
    int32_t cfa_size;
    int32_t cfa[36];
    float black[36];
    float white;
    float baseline_exposure;
    float wb_gain[3];
    int32_t has_maker_matrix;
    float maker_matrix[9];
} rawdecode_info;

/* Of all files that can be read, such as ".orf .cr2". */
RAWDECODE_C_API const char * rawdecode_extensions(void);
/* The others return 0 on success, otherwise a rawdecode::Status value. */
RAWDECODE_C_API int rawdecode_open(const char * path, rawdecode_file ** file);
RAWDECODE_C_API int rawdecode_get_info(const rawdecode_file * file, rawdecode_info * info);
RAWDECODE_C_API int rawdecode_decode(rawdecode_file * file, uint16_t * mosaic);
RAWDECODE_C_API const char * rawdecode_message(const rawdecode_file * file);
/* Must be called even when rawdecode_open fails and sets *file. */
RAWDECODE_C_API void rawdecode_close(rawdecode_file * file);

#ifdef __cplusplus
}
#endif
