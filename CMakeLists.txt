cmake_minimum_required(VERSION 3.0)

project(dcraw)

add_executable(dcraw dcraw.c)


target_compile_definitions(dcraw PRIVATE -DNO_JASPER=1 -DNO_JPEG=1 -DNO_LCMS=1)