/* libogc uses r2 as the small-data base, not a TLS pointer, so
 * _Thread_local variables would read and write unrelated memory. */
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_PNG
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
