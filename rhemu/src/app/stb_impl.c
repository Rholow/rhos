/* RH-Emu — as implementações do stb (third_party/stb, domínio público ou MIT), só aqui (Prompt V, D-455 e D-459).
 * stb_truetype: a fonte lisa do app. stb_image: as capas em PNG e JPG, lidas da memória. stb_image_write: a capa reduzida
 * gravada em PNG no cartão. Nada aqui lê ou grava arquivo sozinho (sem stdio): o app entrega e recebe os bytes. */
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_THREAD_LOCALS
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
