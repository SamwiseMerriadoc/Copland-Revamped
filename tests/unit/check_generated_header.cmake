# The words in hfs_exchange_extents.h are compiled from sources that CI cannot compile (it has no PowerPC cross
# compiler). The header records the compiler and a SHA-256 of each source; this fails when a source was changed
# without running ppc/build.sh. Run with -DDIR=<tools/host/goldenpatch>.
file(READ ${DIR}/hfs_exchange_extents.h header)
if(NOT header MATCHES "\n \\* compiler: [^\n]+\n")
    message(FATAL_ERROR "hfs_exchange_extents.h does not name the compiler that made it")
endif()
foreach(source hfs_exchange_extents.c veneers.S build.sh)
    file(SHA256 ${DIR}/ppc/${source} hash)
    string(FIND "${header}" " * sha256 ${source} ${hash}\n" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "ppc/${source} is not the source of hfs_exchange_extents.h (sha256 ${hash}): run ppc/build.sh")
    endif()
endforeach()
