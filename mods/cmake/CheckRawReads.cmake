# Check that shared code (the importer, RE-Play's core and the game readers) reads game data only in
# ways that are safe at any address (import/core/pe_bytes.h):
#   1. no raw cast to a wider number: *(uint16_t *)(p + 3) is undefined at an odd address. Use
#      pe_le16 and the rest. Reading a field of the program's own struct through its address,
#      *(ULONG *)&work->Routine_0, is allowed: that memory is the program's and aligned.
#   2. no file's own copy of a little-endian reader (le16, rd32, get16...): there is one, pe_bytes.h.
#   3. every script record view (a typedef named *_REC) is checked byte-aligned with
#      PE_BYTES_VIEW_CHECK in the same file.
# Runs without a compiler, like CheckRePortability.cmake. -DROOT=<mods folder> checks another tree.
cmake_minimum_required(VERSION 3.16)
if(DEFINED ROOT)
    set(mods "${ROOT}")
else()
    set(mods "${CMAKE_CURRENT_LIST_DIR}/..")
endif()
file(GLOB_RECURSE importer "${mods}/import/core/*.c" "${mods}/import/core/*.h" "${mods}/import/world/*.c" "${mods}/import/world/*.h")
file(GLOB runtime "${mods}/pe_re_play/*.c" "${mods}/pe_re_play/*.h")
file(GLOB_RECURSE readers "${mods}/pe_src_*/*.c" "${mods}/pe_src_*/*.h")

set(literal [=["[^"\\]*(\\.[^"\\]*)*"|'[^'\\]*(\\.[^'\\]*)*']=])
set(block_comment [=[/\*([^*]|\*+[^*/])*\*+/]=])
set(line_comment [=[//[^
]*]=])
set(sp "[ 	]*")
set(wide "(u?int(16|32|64)_t|U?SHORT|U?LONG|[us](16|32)|short|int|long|unsigned|float|double)")
# A dereferenced cast to a wider number, not followed by & (the program's own field)
set(cast "\\*${sp}\\(${sp}(const[ 	]+)?${wide}([ 	]+(short|int|long))?${sp}\\*${sp}\\)${sp}[^& 	]")
set(reader_name "(w_|str_)?(le|be|rd|get|read|g)(16|32)s?|s16|u16le")
set(reader "static[ 	]+(inline[ 	]+)?[A-Za-z_0-9]+([ 	]+[A-Za-z_0-9]+)?[ 	]+(${reader_name})${sp}\\(${sp}const[ 	]+(uint8_t|unsigned char|UCHAR)${sp}\\*")
set(record "}${sp}[A-Za-z_0-9]+_REC${sp}@")

set(errors "")
foreach(file IN LISTS importer runtime readers)
    if(file MATCHES "/pe_bytes\\.h$")
        continue()
    endif()
    file(READ "${file}" code)
    file(RELATIVE_PATH path "${mods}" "${file}")
    string(REPLACE "\\\n" "" code "${code}")
    string(REGEX REPLACE "[][;]" " " flat "${code}")
    string(REGEX MATCHALL "${block_comment}|${line_comment}|${literal}|${cast}|${reader}" tokens "${flat}")
    foreach(tok IN LISTS tokens)
        if(tok MATCHES "^(/\\*|//|[\"'])")
            continue()
        elseif(tok MATCHES "^static")
            string(APPEND errors "\n  ${path}: its own byte reader ${tok}...: use pe_bytes.h")
        else()
            string(APPEND errors "\n  ${path}: raw cast ${tok}...: read with pe_bytes.h (pe_le16 and the rest)")
        endif()
    endforeach()
    # records: comments and literals removed, ; written as @ so a match stays one list item
    string(REGEX REPLACE "${block_comment}|${line_comment}|${literal}" " " bare "${code}")
    string(REPLACE ";" "@" bare "${bare}")
    string(REGEX REPLACE "[][]" " " bare "${bare}")
    string(REGEX MATCHALL "${record}" records "${bare}")
    foreach(rec IN LISTS records)
        string(REGEX REPLACE "^}${sp}([A-Za-z_0-9]+)${sp}@$" "\\1" name "${rec}")
        if(NOT bare MATCHES "PE_BYTES_VIEW_CHECK${sp}\\(${sp}${name}${sp},")
            string(APPEND errors "\n  ${path}: ${name} is laid over game bytes without PE_BYTES_VIEW_CHECK(${name}, size)")
        endif()
    endforeach()
endforeach()

if(errors)
    message(FATAL_ERROR "Game data read in a way that is unsafe at some addresses:${errors}")
endif()
