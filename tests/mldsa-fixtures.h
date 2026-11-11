/* *****************************************************************************
Shared test fixtures - ML-DSA-44 certificates and keys (RFC 9881)

    mlca        ML-DSA-44 CA, self-signed (CA:TRUE, keyCertSign + cRLSign)
      -> ml          ML-DSA-44 leaf
      -> p256_by_ml  P-256 leaf (ML-DSA issuer)
    p256ca      P-256 CA, self-signed, ecdsa-with-SHA256
      -> ml_by_p256  ML-DSA-44 leaf (the `ml` key, ECDSA issuer)

Leaves: CN=localhost, SAN DNS:localhost, CA:FALSE, digitalSignature, EKU
serverAuth + clientAuth. Valid 2025-01-01 .. 2125-12-31, serials
0x4401-0x4406. key_seed / key_priv / key_both: the `ml` leaf key in the three
RFC 9881 PKCS#8 forms (seed, expandedKey, both); spki: its public key.
Test-only keys, all reproducible (byte-identical output):

    ML-DSA keys: openssl genpkey -algorithm ML-DSA-44 -pkeyopt hexseed:<seed>
      seeds: mlca 000102..1f, ml 202122..3f (32 bytes each)
    P-256 keys: private scalars 0x11 * 32 (p256ca) and 0x22 * 32 (p256_by_ml)
    certs: openssl req -x509 / openssl x509 -req ... -set_serial <n>
      -not_before 20250101000000Z -not_after 21251231235959Z, signed with
      -sigopt deterministic:1 (ML-DSA) or -sha256 -sigopt nonce-type:1 (ECDSA)
    keys: openssl pkey -outform DER
      -provparam ml-dsa.output_formats=seed-only|priv-only|seed-priv
PEM text over 4095 characters (the ISO C literal minimum) is a NULL-terminated
line array `<name>_lines`; join it with fio___test_mldsa_pem.
Generated with OpenSSL 3.6.1.
***************************************************************************** */
#ifndef H___FIO_TEST_MLDSA_FIXTURES_H
#define H___FIO_TEST_MLDSA_FIXTURES_H

/** Joins a NULL-terminated PEM line array into `dst` (NUL-terminated);
 * returns the text length. */
FIO_SFUNC size_t fio___test_mldsa_pem(char *dst,
                                      size_t cap,
                                      const char *const *lines) {
  size_t len = 0;
  for (; *lines; ++lines) {
    size_t n = FIO_STRLEN(*lines);
    FIO_ASSERT(len + n < cap, "ML-DSA PEM fixture overflow");
    FIO_MEMCPY(dst + len, *lines, n);
    len += n;
  }
  dst[len] = 0;
  return len;
}

/* mlca (CERTIFICATE, 5425 PEM bytes) */
static const char *const fio___test_mldsa_mlca_lines[] = {
    "-----BEGIN CERTIFICATE-----\n",
    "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\n",
    "BCEuQlBUW3F1gI+Ql63J1t0AAAAAAAAAESA4SQ==\n",
    "-----END CERTIFICATE-----\n",
    NULL};

/* ml (CERTIFICATE, 5527 PEM bytes) */
static const char *const fio___test_mldsa_ml_lines[] = {
    "-----BEGIN CERTIFICATE-----\n",
    "MIIPxTCCBjugAwIBAgICRAIwCwYJYIZIAWUDBAMRMBwxGjAYBgNVBAMMEU1MLURT\n",
    "QS00NCBUZXN0IENBMCAXDTI1MDEwMTAwMDAwMFoYDzIxMjUxMjMxMjM1OTU5WjAU\n",
    "MRIwEAYDVQQDDAlsb2NhbGhvc3QwggUyMAsGCWCGSAFlAwQDEQOCBSEAFSHvzGa5\n",
    "czJZDGTxYIe0mRGJQnZKJ0s2SB644TF4AmPo1OOjfSpfHp1cI8fmX1ybxa8GCfbh\n",
    "RI7gT6WociR1KXymAdH0jpCJRVeNRTjs3eojTQGipqfOOqpbfPCCF1NXvSoBgRxO\n",
    "ZaFe1atMXm6X0P7gfi6G0piySykkCVsgIujx6iC/iA0wScqTSSfuLhdtj1frTSgb\n",
    "7yZ5aP6BPlzR7SqNeFQUhkEjU34iS2KH6QokIOtS9Xv6xOI907qg5QWYwWEMax2u\n",
    "hWsuI3hDIklxrGe6VWg/Mw+iQjpvMOJGbHmvHssQCuclGX2L8yRGXgOP3TBJVSHA\n",
    "MVq8/vOBxAy5ACNkFggVB+j+EcrPJOPBJ0FADe8XQN+SsjGpZlJqFwOyWoz5TLL0\n",
    "rwH53TXz3iL+5XbZfsqMHZvYPi/yh4g4KllZFWOVAyvmRKAnIqw8zdSQvN/FUo3P\n",
    "iyvxWLuzaVwvGVO/TGt4T8NiuI/nTzm6ZsceEHxnm1LrF2wsI/ua/g+7ODR+qsw4\n",
    "3N74P3MrolK+G1PvH5q/eLrdXCjwvF8+cdNyAQGD3Tb8ucNAtJJSrENZZjtMxGxF\n",
    "Gu0HconpHj6DnM0cTSK2UleEbHHCGPC+3YIugWIgueJol2gLzjQQXrWHHuczp0pu\n",
    "mnMXqWxjcL1sBveUX6TBU4fGsEXsYUtyedT0uYLm1gh8Ge6g4vz0sa3TwhZqr5es\n",
    "7LPAfAbk9Z3q2uyUKSUMi/KEvuy9n6pFQfJeU7i/GJ7yg9FOPAeP8Y2RZs8AWcgE\n",
    "spCUgNik6z/DarKnD1ipQZXfkLrd6EKrneQxHOrwJMfeJPgDExdhPP7a9iVB49ZM\n",
    "YaKBqPAIJLactKaLbPI+y7PI1FiiLgTsyWe2WforsxdO31iYO805d8QECbsoPzkR\n",
    "zNhG25sJTsEq+U59DXVhX1zigQZmTPHdF0s/KamoG2+sdl+D82AuCwgy6WZ3Kpzx\n",
    "AOMAKEIw4R9+3xeygVL2RX292R7FQRB3Z61AnYvoOW/qC6mNyFXlUzjYuXDyRh7P\n",
    "tQYEoR2cWh//ZCszqH9cveOuNgs6NS3vmTfqEYNecNUDqPHBSowfS2pZtmtkly0j\n",
    "rRO6LLbKS+7oZ45apcvwVPg/UYA+iVA9UIahI/CzdrcgqrIXnkfb424Dr9FJS+3w\n",
    "0OBmfF5wzEsBCS1hhY54MI8/1/Pt+AEwUfKqX6w/Lb03rPIIJWfA5377TrF1BFFT\n",
    "65CpVXtfnD7HL5dqeVdCppniGoJVHAq5KbSDYOH1SCgUIWHqbgdsg7e8rhj9S9fm\n",
    "XWwrVLZn2mKRVeTCb6sTPS5SKG2Vkacbxxd7x7RdgpBAxWTzv0Bi7Y1/XFqa6Byh\n",
    "We4yg6BOizjwaz5U37QmO3mxlQa0E5J1o0xgaNI1uWF5A2r3TXQcRfZhlFaB7gkr\n",
    "mANGb19N5rOKkyv6un4PL49vPSrbl7JKZxh/lRP/HWcmeqelBOYWVTMO6Z+xVeUV\n",
    "KnXZq9rBSJdnSSffUGSVb9p19rexVjqi339NKcGhW4gr2PYfx85b/rxiFi5qMwFq\n",
    "ql4Z9zKKPN+l+8C4ukvXxhJ4JlEZLUYL72Gp5CIkX6HCx8d5kW1oC6kgzNCIge7Z\n",
    "AWWEqMYTG5rXmhHQEA35D5hu8Ds30DA1kg9h9MwVD8wf/yc3bA+Oeyy66Mey8nYp\n",
    "1Ie7aXjW7iUBIWwIHOyfdTyp8knqFiPRQzwv7Wu2BIhc/BvdnB0d6+dLyOXh76MD\n",
    "LnehhuWavGI7/qOBljCBkzAMBgNVHRMBAf8EAjAAMA4GA1UdDwEB/wQEAwIHgDAd\n",
    "BgNVHSUEFjAUBggrBgEFBQcDAQYIKwYBBQUHAwIwFAYDVR0RBA0wC4IJbG9jYWxo\n",
    "b3N0MB0GA1UdDgQWBBTMSXll03Hv2b0IQpXk11n/7mO9GjAfBgNVHSMEGDAWgBR3\n",
    "3ehTDqr+uctHDuvzNoYaHWth7jALBglghkgBZQMEAxEDggl1AGnHy3IcDcSJTM49\n",
    "IMXNMUwzQzEj4kJNWPzJHU9OwA0sXo9RKmQrUuUCqJBPn1pXEnvrirT8xdoQuZFb\n",
    "eMr6ml7RvJE3uQJ0pgvZOif5QAoDVb4h18v5LUholQZOVyj4rP0ttIOczhGY2lyR\n",
    "xTwJbr+t3WCjpn+ort6bIvzoKJsmtHZU/LYK1vkM+orckckb3QKLepP9KbCP8QHO\n",
    "Qi/gPks9DJDMjNo43Uoruyf7+nKynieyJ7zGm1Rh15uK09FfTxqJxunULFRpE/2A\n",
    "5HTZcldCkTsq64G7l2OrqXnbv8Sp+w1e+pvusGVUlZ+UpHU5lxhUaa1AiELip17o\n",
    "44b5111cDx1DpDWGUJbzIrP/3p+p1ZhE7dIzXSikcDQCp5wRILBRtu927hLg8Jms\n",
    "cKwb/g1R5wfOEEzJmC04UV776eFHAuNIsQfT9qTFF16G8IhT1vh01sEIr57L3v1m\n",
    "aDIOiQkqHzbh8yNmp/IJuyZ3alKZ8UbTCkdYTU1FPgi6R5KJ6bd76zZ3uTBkCji1\n",
    "FNGhmjF42bffwmjRfGkCHOeW2yw9FHs1ec++DUbg7Lb2F7lTX7Ox/s8II/OdiIck\n",
    "3fJvqxmWK+j3klAMBfhTKKzo2AmLNy3vbUJlG7LbA33rV6vYEna0Xqhl2fVvX/On\n",
    "JbxUFb/gdamAxSetvPOhYKttMTH2J6KP2d1UySVn1Ro7YnmhmD+NPIHzw+ZD/GS2\n",
    "uzfvmegCkip9By9jBkRy3X+0Lu5+gofnZ4yfgVwz/kqDwV2AkIkjIfNfIHG4gk5p\n",
    "ZvGs/KcQG14oi+v39LvOfphmlQwseIFTdUzC00Aliyvn747pkVyLCIqstURDixb4\n",
    "0lYqGh0ZlRoCKJ85CYy8rx+iUWLJCvvg7vNVrcf2g5L7VY3aIVqw7Lzm1ApJmm6a\n",
    "H7NEa2MBoAR14M0tgcm1EtdZxgnG5IOt0LLr9iT5SUEygBiOm4UUULnH2DYgOiVB\n",
    "UaSQNrrp8En2mebov0Q/hxisuXY9W9q+jHZjDWo+Xaq+5yUnWnail7Hn1W/y0rqQ\n",
    "6ahLNsM7GYldbC/gc/qCKnaEr+mULJUrUbvxLhZ3r4acIRnLwOtlmbD+VEyRUWfg\n",
    "/LJV2SwQADmvKZagENS74LwfN2lA6XaKMKiZYZjbm1H9300ToXjfv0qCJOdWST4G\n",
    "TcMIjA5Rtu35vaXAJY9ENe1vf8kBFl+G4NOKcm6RfKLXBBFn5934X9yjmiTHXETZ\n",
    "JLFOgkGkxzSJKbrVxM/E8kG5rexUt1QxOL65ySE0gUwB25p6Qh+XBJmAU/1151EF\n",
    "lEEH/qJAq456l4ullpoLiNA0Ykz4zqIQ93gjDkfMQR0EGJTvgl/OK8gp5VIiM4rv\n",
    "ulbzYZFRm0HsxdEW2gU2GXp2ILcFPBS3LtaYZrHsjMCn06LB0acZWclRyiytZ4+A\n",
    "wl09W8GDcL0Uv0ywLfazeEANMA6toi0xiqH8YGKzJWyQtBzeCFxbNlgfQRYsoDts\n",
    "chUXj22ba9bE4yERks+cNgu7s7Sy6RbIWUJhL2zxdrShU7Hu3w9wYTc5irTZm8N4\n",
    "bYpJ6OnYBKEga7Y2Dp4a7x9HcKjv3kaoP8pKEd3alTaJj1cnh+NJRcwvit3XVmZt\n",
    "aP7ipcZa4xNCA2ne+HjlJu7knhz9PfaKRNE9q5udW4SvZmZ5AIEuXQvM0ilmHdWX\n",
    "XtJMfQZDDunrcWVVv7gRuL2fpsn/JjUSXIJ621choduNeO3wFhPYoF47BTblcVwq\n",
    "Tfe9OnFSggOXHm3QRdbvQu2OcpQHvXhA7w1QXfnzEkoNDjcZ46XfijFjyL42dDEy\n",
    "AOJPXPDxCxTW5z4vxK/OyFY6+BcJHyuoeQx8Ksh1n+n4M8JeQ4vYdJVvrxlXwc8F\n",
    "Yr11qbxJ4dlZWrOqY6JvcgGg/BCtwnMBuA0Jwae7ssxefzAMw5/YYd5VOfhV7Sx6\n",
    "9GMyjdeN8cmiKbPNxhO31mt31bmF+X4yz2mwu5cKhekedfEBRtEN1AOnlZ3QPzle\n",
    "xs835BgVs+soTkG/lTaNETNuqwNykfl9DM09b0Voq48CEVnwW/HJ7TCRsDvViuCx\n",
    "MFDOmEK8ica6S23e9dL1WBaBqc/qA33zP7iPR4uPuUDHkEreYSFfcVs+4qnWA/iG\n",
    "CWCjtkqiewv2aCBqf7R7lyNIpKxGiDjXWiziAeP+dveKquvXz02q6g//w223TU4S\n",
    "XxbLDduYKJd7xo+cweHhbH6xaGCJSa/r3QK580oD9/eMc7L3s6bKbkjv4hzKre/G\n",
    "mBhTHQ0Mvs727bxxxtDU7/0uL2URlKGMgNJKWQmV7ObquJK73JCC0DaHqTWBxXhF\n",
    "1IWLFaIGkovrxGEzcclQ5cE4RdEUYAlIRA5+32E20iXZJ28pvrWUVxKDLWTampkW\n",
    "X88kW/MBTlc6Xwl8Rm21wxAr2vsr8fdKLQUBvttaVAE/7NAlxXp+s4NyviTMU0GN\n",
    "Z2IkZdMBJPDEw5zN/yHCe56ZhJmGYMAQnsMMiLECyWACEWODE5nHbItYFmBaoY7D\n",
    "fpM29IhFa94aMPc2C0tT+CajDTESR6r7fEdmftFwpbrrSjG+G/Tj0aO9mRA9IEl0\n",
    "PusXjvnYJGf+prc6iyFLuI7JWpgld+MKr9eb7y/QJmPhGNc9bsTcuSzX1l/I5tXY\n",
    "H5m5GRWhavFMe4FNB9VdLCEGT/G4dzWD4w3aYiSpDQAZ1JMrLo3XoGTfd98pNUXB\n",
    "REy7qbsXtZnj7Cekp05utEcOc6qarOKk6jiMDyf3SSbuXy9vQ3dfjaKyxKWT3pDB\n",
    "nAdW3oXTrbtzcOBJgbjSmomvrPpkgGS37bIl4oJNtVRWDiSmCg7ax04pX87x8+MO\n",
    "29pDnYzOYfdd51yXPDGc0jNcW2E+ZQ7yisj1zO2MgKvZOxIdSAHghklRwtXWwfRr\n",
    "h4DXx+bKf5eA3MFJ7sjWMm3LZUxrG69afTrJcOa+eLJUav0DkrfY4827ZyuhAsDr\n",
    "oGUmEMnkzNQs5f4LCGVglhERGBHUOt33aGgoXVgk0ZJ++YgZqv3GXHAvGw00Fnop\n",
    "dLgX60LLJtLf6nKnNVrzZoQjsWX3KMdLdOLtf1uS87U0HtXAF+avTvRNLucJDexd\n",
    "aZUHuxR9IatQsAwKmwR1QeWrwdzfE01naGtuc37X/hFKT1VWb3CKkZWnrQAHCQ4f\n",
    "LzdHVmtxfpqguMDH4/QJDhVeaHJ5i5OXqq230dQAAAAAAAAAAAAAAAAAAAAAAAAA\n",
    "AAAAAAAKFik4\n",
    "-----END CERTIFICATE-----\n",
    NULL};

/* p256ca (CERTIFICATE, 579 PEM bytes) */
static const char fio___test_mldsa_p256ca[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBfjCCASSgAwIBAgICRAQwCgYIKoZIzj0EAwIwJTEjMCEGA1UEAwwaUC0yNTYg\n"
    "VGVzdCBDQSAoTUwtRFNBIG1peCkwIBcNMjUwMTAxMDAwMDAwWhgPMjEyNTEyMzEy\n"
    "MzU5NTlaMCUxIzAhBgNVBAMMGlAtMjU2IFRlc3QgQ0EgKE1MLURTQSBtaXgpMFkw\n"
    "EwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEAhfmF/C2RDkoJ4+WmZ5pojpPLBUr321s\n"
    "32bluAKC1O0ZSn3ry5dxLS3aPKhaqHZaVvRfx1hZllLyiXxlMG5XlKNCMEAwDwYD\n"
    "VR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMCAQYwHQYDVR0OBBYEFDPKa8XpIOa+\n"
    "wqFs4Hpw6CgrzWjRMAoGCCqGSM49BAMCA0gAMEUCIQC90HrL3si2ntrcKhO7LzEa\n"
    "YRNt2Rs6ECJF+SIvz5vB0AIgEM+U4aa/X1+bSHUPe1COrMjdUcfsMR7H7GUB7qnI\n"
    "/dc=\n"
    "-----END CERTIFICATE-----\n";

/* ml_by_p256 (CERTIFICATE, 2354 PEM bytes) */
static const char fio___test_mldsa_ml_by_p256[] =
    "-----BEGIN CERTIFICATE-----\n"
    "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\n"
    "+F6HuLJQ2iMPJfUW/cG5S0s=\n"
    "-----END CERTIFICATE-----\n";

/* p256_by_ml (CERTIFICATE, 3845 PEM bytes) */
static const char fio___test_mldsa_p256_by_ml[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIK6jCCAWCgAwIBAgICRAYwCwYJYIZIAWUDBAMRMBwxGjAYBgNVBAMMEU1MLURT\n"
    "QS00NCBUZXN0IENBMCAXDTI1MDEwMTAwMDAwMFoYDzIxMjUxMjMxMjM1OTU5WjAU\n"
    "MRIwEAYDVQQDDAlsb2NhbGhvc3QwWTATBgcqhkjOPQIBBggqhkjOPQMBBwNCAATW\n"
    "WpOXfKo9GwgYUv9Xp55GXxZgV3MEuurVBd06SFic81AYXolTct9iIeo6E3VX5HP9\n"
    "22dV8FvVB8PFM/zpyRKFo4GWMIGTMAwGA1UdEwEB/wQCMAAwDgYDVR0PAQH/BAQD\n"
    "AgeAMB0GA1UdJQQWMBQGCCsGAQUFBwMBBggrBgEFBQcDAjAUBgNVHREEDTALggls\n"
    "b2NhbGhvc3QwHQYDVR0OBBYEFAtpk/EtB1XfY6liKv7gCqyIy2nbMB8GA1UdIwQY\n"
    "MBaAFHfd6FMOqv65y0cO6/M2hhoda2HuMAsGCWCGSAFlAwQDEQOCCXUABvJVO+zw\n"
    "dUKwobG53kFuaEzGzJJEU98a2pUVXvrTy/VhxkhD5Ai/eE1ckTsA3ejjmmkybW/b\n"
    "JrJeRN0VnT67pmW4A/nuCEpFXtGiOFoWxFJnB8Od4RgKWfVRZoYsLNCCky9e+neM\n"
    "DEMjd0p2Ua/IKfF2IZK8zWpvNk8A+fMBxs2/95jZfl+iMQ8A/PWZPHPT4EOoo7h+\n"
    "SpbGh9StpMCtXvk5LHAm34VaDWp0DE7NwAajMzdqeezADCxnXZLF8iDme0sbJWSG\n"
    "Bfs2HGy1RAbkJja0E+IKlnvcg/xXr2qqqoqRKEVIpyum4GuSZZi56p+8P5qXde7w\n"
    "7Z0HCuc/i12+HDOKYMos9dTpjjABc314otXT3qbKf7GfHwqQHWViFjtVSm/wfXJt\n"
    "YwlhZF8VdRgh/jGxLCPT/+3CpGLQ8EQfi+wCwGRtOzkfxq0TLRP4beinxq4UUaYT\n"
    "gmE6Agfpe1qNiW2m2bsv8grZb3M5BEohRKU93A0GESYby7QSbhEjmU7DBJpfDyMs\n"
    "sSiLd9K2Y3fQT6qSw0/BiiIYnxzwSr3CAzds2jl7WYe/JiASsPiXUmacWSfKOp4i\n"
    "H37GAvAZwTbJUuqDcEDfkfkOFcGBom1ORv01QReuB40Y0b8bqDpjPDdniv3eydJ5\n"
    "c+L4cfA5n1WST3u/tVXFk1uxpFnmf5SMUQvGZB2NzUdMKRC7XPgxEa/c77TMCBLQ\n"
    "4lllxYUXHo8B7Y6PIwLnTuabog0v/7tiAN28E5B+OkkXyr2eKDGHbGqxGq58sxaU\n"
    "p2b+wbYj5kPvdSYLpyTjdzioHSSgTb1y/HRcBsrsYay0PeA42hO0EmW1vcKz52+t\n"
    "j7gqzkc2i+ARU1cHkB13mCuYXDzS0bCO6pYRIix6kgjxQqpt8a17McGu5ua3STjm\n"
    "hsCIhibDb7+6NXj5589KDp0QxdYjMYR19cSTa+Awum22Gt86DnR+lahtSytILGms\n"
    "ah7vQ4KvSYm3HLIXiQqHR7JYz9Bb/AKpr04RuUfVQ4ieNmOkHYHHTQLzWhIVX14B\n"
    "rSEsX3gwd6VXpqhUzpwzqt7CC1DinhgyMpkZMF/7h9GLfdGhNSdNwyjyDRpCsWrK\n"
    "u5MNgeFv3JpPFCkE0uLMEmHVwwM7z/fRamZJoOjeiUp+l6hb8rQ8TiTQJB7xSmcN\n"
    "YZmxVpquJTaSVzVd3kogZwhGQNUG/qfUNAKG94T7lUJFLx3Iyqt6+VL5AuhEC+f7\n"
    "DU03LttMDakWKuAa2ehXj52mlloU+81en1MDczOSkItQmoSKKho7fvRm5C3YbYF3\n"
    "q/ECrXVKxiQyhhhZSRUn1nq0Ha13KrkBt6TJmG/CDbDWnxkeUQkToUdeoXGwjljo\n"
    "YqmOgXaBpizcGAml2Kz3khBN91Xt3W+8sSjff2ImLC0trJGsmXrMTe2VY6wdy6By\n"
    "K3eystswe1DN0mz24ErhN5Ef0SOGI1/R+uOGzmz1ZE089H1h/mOvQU3o7nsZp5uB\n"
    "W7YTy2WgCd/UJHLDpdsW/O5VAEFRD3ylLvhX8H0uTjHC4NuGsFnn9nof4MmoRGAu\n"
    "98krBc/uTa+8Pt/WrZs0LhZWSqSDkFMFSIn4eVQJLHLt76FxjuERaX33fa7qB7ur\n"
    "0h0lN/ho/O2TJzOaG5tP+46OJ4uXLWBYt2GCGnB5gHU+cdzZq0TwbVO81uUh4L/0\n"
    "K4liTFfjW/qPyQeMoZxp5DzPbKJ2wZfDcbNpHKmPF/0c/cEX78NTL/3tYLCGJ2vq\n"
    "HcMIw5lrsM3aAS4//XqkUZJ32+nzVBE48U2bCJqoEGM7mfHjPQwlD9ErISULz430\n"
    "hEDcpepu2B4YDwYsxEcXbFMGhR6rnQzJhAOflF7KgPRzKL/f5qWGWt/FtDnRCVA0\n"
    "Nqg879wbzsOXrYz8azHMiXtOE+5nHPoO6nOyq2AKi1cO2TX6WZkjpyg9S0UOLn5i\n"
    "7CduCzncyM6al6UjqTulCPn9cIe9JuWMg+GJI5RpRYLxyv9GEAzUeI0ty/m4RPsN\n"
    "4xi/PM7qEr4zSZMfM3s9pQ9RGFiQAndUk92F5hVjc1E+S6yPoKSHrThFRzarmqqO\n"
    "dsejHMM2UgIMwDqaonC0nyTMBjrQH7Y4tE43Le6mtMUaf8e5Hhbta3g8tTm3Bte/\n"
    "p7W7Rbbuk82irvdbgtgVNlls5jSFVmZWrEWtwnQWAro6ZtjvrOxLxDWUWuDrG7YI\n"
    "7PouUBc0WekNjzlcQu+CLEP/7sobBXqL6pIkQt2x1eAys8kpExYlCLNnYyVXGwXw\n"
    "OV5Bnk0s+87uSCl/znlJkgACRDo6mVTIEimSkCIOl/etarS5Gb4hnoIHfQ7wvnyL\n"
    "qzSKdqS6C2LNKYhyItypU/JdxR4O+IwfZWOwDVW9t5ZIH/uO4UfL1fc7PDpxDT6U\n"
    "sfGG1v4p3xPcQPenI6k/uVGmwFZLcyinzxNZ6oCZ/lXVJCnFXaTDbCwKCUy1d/Sk\n"
    "UaGghw/3YDb2SCnxTH1uXJnTfyRMIA3eI1RuXn3eojD8Fl3pVxNI43VTGjJ2dOBU\n"
    "f7ep+M8tviIescsEMBBtCqZ3MkXqu1WHQyzyGi0gho9mFSgeY4RkoKPh5lnymE2m\n"
    "oktJ3v3cA9HYWeaLqkZmTZNguaVn9fpPnzueaS3HXKWh3blpm66C1B9txkLZZA5b\n"
    "uIeZ/xCmQqr/niqGZkYZxpoz4jagDxjn6mRO5fVTqnT0htL7Z0fmleNHOdyYyulp\n"
    "pzg9m5xtgzVs0XF4PmJOQNY82l8ILu7h1TZAnfPK3995Nx2QVyRPrORf9cTYk7ak\n"
    "joNDXGmSV1BmiCXwVIhMfZKg/CZ2gOm3dUK4AgTmolwhNtgn6984Y/zlPMt+jbaq\n"
    "0r7CFzFv8DpcIrQT6LVCs5WjoUcEXnKOx90lvor3oFjnz9MxV56wZJao6nn39ohP\n"
    "EHZ0zg9T4OT7ALZlGQmpLj3WN2RmIO13o0cIZbDvSb+8eUsW2SX3QAZYDnk89FAv\n"
    "rEVloIT7hoOsYxFq3h9if84/naQNS3tHZ4c7Vn7WqMbMQU00pi9/s19pqkzw/S5z\n"
    "2nMoT+P5ClfTU1TqE5v2J85+MygUE6I4ePGONQ24szedbod0biJ0nLW9c41BZbC8\n"
    "HNIBVXMQUjrdoOgBqXdJ4S7PTAysnBWB9/gaM1GEnbPQ8hQkJTZNV1tiaHF0e4SZ\n"
    "xMbc3vwWKi86Pk9SaX+InqG2uNrt8AMJESJFXWJoe4SdtsfMztD4AAAAAAAAAAAA\n"
    "AAAAAAAAAAAAAAgbLD0=\n"
    "-----END CERTIFICATE-----\n";

/* key_seed (PRIVATE KEY, 128 PEM bytes) */
static const char fio___test_mldsa_key_seed[] =
    "-----BEGIN PRIVATE KEY-----\n"
    "MDQCAQAwCwYJYIZIAWUDBAMRBCKAICAhIiMkJSYnKCkqKywtLi8wMTIzNDU2Nzg5\n"
    "Ojs8PT4/\n"
    "-----END PRIVATE KEY-----\n";

/* key_priv (PRIVATE KEY, 3560 PEM bytes) */
static const char fio___test_mldsa_key_priv[] =
    "-----BEGIN PRIVATE KEY-----\n"
    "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\n"
    "-----END PRIVATE KEY-----\n";

/* key_both (PRIVATE KEY, 3613 PEM bytes) */
static const char fio___test_mldsa_key_both[] =
    "-----BEGIN PRIVATE KEY-----\n"
    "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\n"
    "-----END PRIVATE KEY-----\n";

/* spki (PUBLIC KEY, 1860 PEM bytes) */
static const char fio___test_mldsa_spki[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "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\n"
    "-----END PUBLIC KEY-----\n";
#endif /* H___FIO_TEST_MLDSA_FIXTURES_H */
