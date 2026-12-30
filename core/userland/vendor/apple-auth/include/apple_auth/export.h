#pragma once
/*
 * This fork's own stand-in for apple-auth's CMake-generated export.h: the vendored ADI module is
 * compiled straight into our own dylib (STORE/ANISETTE=1, build.sh), never a separate shared
 * library crossing a DLL boundary, so no visibility export/import macro is needed.
 */
#define APPLE_AUTH_EXPORT
