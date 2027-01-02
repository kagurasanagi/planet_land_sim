# 変換したシェーダー（SPIR-V）を、C++ に入れる数の並びにする
file(READ ${IN} hex HEX)
string(REGEX REPLACE "(..)(..)(..)(..)" "0x\\4\\3\\2\\1," body ${hex})
file(WRITE ${OUT} "static const uint32_t ${NAME}[] = {${body}};\n")
