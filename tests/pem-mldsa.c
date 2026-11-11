/* *****************************************************************************
Test for 157 pem.h with ML-DSA-44 support (FIO_MLDSA)

Runs every pem.c test in a build that includes the ML-DSA module, so PKCS#8
ML-DSA-44 keys load (RFC 9881); pem.c itself is the build without it. Both
builds must pass.
***************************************************************************** */
#define FIO_MLDSA
#include "pem.c"
