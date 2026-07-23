file(READ ${INPUT} HEX_CONTENT HEX)
string(REGEX REPLACE "(..)" "0x\\1," BYTES ${HEX_CONTENT})
file(SIZE ${INPUT} FILE_SIZE)

file(WRITE ${OUTPUT}
  "#pragma once\n"
  "#include <cstddef>\n"
  "static const unsigned char ${VAR_NAME}[] = {${BYTES}};\n"
  "static const size_t ${VAR_NAME}_len = ${FILE_SIZE};\n"
)