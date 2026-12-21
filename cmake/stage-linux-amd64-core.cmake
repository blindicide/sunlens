cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED STAGE OR "${STAGE}" STREQUAL "" OR NOT IS_DIRECTORY "${STAGE}")
    message(FATAL_ERROR "Specify an existing staging directory with -DSTAGE=...")
endif()

set(name "sing-box-1.14.5-linux-amd64")
set(downloads "${STAGE}/.sing-box-download")
set(archive "${downloads}/${name}.tar.gz")
file(MAKE_DIRECTORY "${downloads}")
file(DOWNLOAD "https://github.com/SagerNet/sing-box/releases/download/v1.14.5/${name}.tar.gz"
    "${archive}"
    EXPECTED_HASH "SHA256=ca57e405be6b7dc79a0efa91823a0cc4d81138cbe4a9aacbfd749c65e6fca3b2"
    TLS_VERIFY ON TIMEOUT 180 INACTIVITY_TIMEOUT 30)
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${downloads}")
file(INSTALL "${downloads}/${name}/sing-box" TYPE PROGRAM
    DESTINATION "${STAGE}/usr/lib/sunlens/cores/sing-box")
file(INSTALL "${downloads}/${name}/libcronet.so" "${downloads}/${name}/LICENSE" TYPE FILE
    DESTINATION "${STAGE}/usr/lib/sunlens/cores/sing-box")
file(REMOVE_RECURSE "${downloads}")
