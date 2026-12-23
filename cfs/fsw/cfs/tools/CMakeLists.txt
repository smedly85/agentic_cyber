# Host tools of the fsw target. Upstream's tools/CMakeLists.txt also builds tools that are not
# vendored (tblCRCTool, commandline-tools); only the table converter is needed.
project(CFETOOLS C)
add_subdirectory(elf2cfetbl)
