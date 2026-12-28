# Writes version.h (OUT) for the checkout in SRC. Runs on every build, but only
# touches the file when something changed.
execute_process(COMMAND git describe --always --dirty --abbrev=7 --exclude=*
    WORKING_DIRECTORY ${SRC} OUTPUT_VARIABLE HASH OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET RESULT_VARIABLE FAILED)
if(FAILED)
  set(HASH unknown)
endif()
string(TIMESTAMP DATE "%Y-%m-%d")
file(CONFIGURE OUTPUT ${OUT} CONTENT
"#define VERSION_HASH \"@HASH@\" /* \"-dirty\": built with uncommitted changes */
#define VERSION_DATE \"@DATE@\" /* day of the build */
" @ONLY)
