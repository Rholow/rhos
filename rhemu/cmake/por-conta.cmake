# Põe a conta que o sombreador divide com o C++ no lugar da marca: cmake -DENTRA=<.comp> -DCONTA=<.inc ou vazio> -DSAI=<arquivo> -P
file(READ "${ENTRA}" texto)
if(CONTA)
  file(READ "${CONTA}" conta)
  string(REPLACE "//@CONTA" "${conta}" texto "${texto}")
endif()
file(WRITE "${SAI}" "${texto}")
