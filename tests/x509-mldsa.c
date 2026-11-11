/* *****************************************************************************
Test for 156 x509.h with ML-DSA-44 support (FIO_MLDSA)

Runs every x509.c test in a build that includes the ML-DSA module, so ML-DSA
keys and signatures are supported (RFC 9881); x509.c itself is the build
without it. Both builds must pass.
***************************************************************************** */
#define FIO_MLDSA
#include "x509.c"
