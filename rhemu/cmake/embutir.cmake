# Transforma um arquivo num .cpp com os bytes dele: cmake -DENTRA=<arquivo> -DSAI=<.cpp> -DNOME=<nome> -P embutir.cmake
file(READ "${ENTRA}" bytes HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
string(REGEX REPLACE "(................................................................................)" "\\1\n" bytes "${bytes}")
file(WRITE "${SAI}" "extern const unsigned char ${NOME}[];\nextern const unsigned ${NOME}Tam;\nalignas(16) const unsigned char ${NOME}[] = {\n${bytes}};\nconst unsigned ${NOME}Tam = sizeof ${NOME};\n")
