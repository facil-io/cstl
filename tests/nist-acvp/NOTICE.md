# NIST ACVP-Server ML-DSA-44 test fixture: notice and provenance

`mldsa44-fixtures.h` in this folder is a test-only fixture. It is used by `tests/mldsa-acvp.c` and is not part of the facil.io library or `fio-stl.h`.

- **License.** The fixture is **not** licensed under the facil.io MIT license. It is derived from data published by the National Institute of Standards and Technology (NIST) and is distributed under the NIST notice reproduced in full below. That notice is the "License" section of the source repository's README.
- **No authorship or copyright claim.** The facil.io authors claim no copyright in the source data. They make no claim about who authored it, including whether it was developed by NIST employees.
- **Acknowledgement.** The source of the test vectors is the National Institute of Standards and Technology (NIST), Automated Cryptographic Validation Protocol (ACVP) Server, <https://github.com/usnistgov/ACVP-Server>.

## Source and pin

- Repository: <https://github.com/usnistgov/ACVP-Server>
- Commit: `c719d09ba78c58c8a2083f0967c23fafb2e088bc` ("RELEASE/v1.1.0.44", 2026-12-01)
- Folder: `gen-val/json-files/ML-DSA-{keyGen,sigGen,sigVer}-FIPS204/` (FIPS 204 final)
- Retrieved: 2026-12-20. The files were checked against these git blob SHAs (`git hash-object`):

| File | Git blob SHA |
|---|---|
| `ML-DSA-keyGen-FIPS204/prompt.json` | `c26a23ea20906da1d8de3722f0a0058af8b56797` |
| `ML-DSA-keyGen-FIPS204/expectedResults.json` | `12bb207f4000ce5476d26ac04d80acc4f358c47c` |
| `ML-DSA-sigGen-FIPS204/prompt.json` | `eb628519843d3670d29df0b6344e4c0643eaae55` |
| `ML-DSA-sigGen-FIPS204/expectedResults.json` | `b433c5833c5cdc9172b8198bde1be902e0d60bbc` |
| `ML-DSA-sigVer-FIPS204/prompt.json` | `1422a45a43c956461c7a7284ac0d97407c757846` |
| `ML-DSA-sigVer-FIPS204/expectedResults.json` | `9feb76ef191f386e4dc9b255219e5db2cf389159` |
| `ML-DSA-sigVer-FIPS204/internalProjection.json` (failure reasons, comments only) | `07b7d2561077dd33f3811df40745f357ae91cf4f` |

Fixture identity:

- `mldsa44-fixtures.h`: SHA-256 `1d924ec1b2f91d9d1f25a1886d7fa48a2f55fe8301d55aacae90ae02c260c004`
- Joined record text (all string pieces concatenated in order): SHA-256 `2d7cd1621ce3abdfe4820e5aac893cc3a1b1ed95f7282d72b3509fc0e26b787e`

## Change notice (modified work)

On 2026-12-20, the pinned JSON files were converted offline into the record text in `mldsa44-fixtures.h`. The nature of the changes:

- **Subset.** Only ML-DSA-44 records from the pure / external-interface groups are kept, using the selection below. HashML-DSA (preHash), internal-interface and external-mu groups and the other parameter sets are dropped, as are the 30 unselected records of the kept groups.
- **Values.** Every kept `tgId`, `tcId`, input value (seed, sk, pk, message, context, rnd, signature under test) and sigVer verdict (`testPassed`) is unchanged. Hex is re-encoded in lowercase.
- **Digests.** The expected keyGen `pk` / `sk` and the expected sigGen `signature` are replaced by their SHA3-256 digests.
- **Layout.** All other JSON fields are dropped. The record layout, the per-record comments (message / context sizes; sigVer reason text from `internalProjection.json`) and the trailer are added. The text is split into C string pieces of at most 72 characters.

## Conversion procedure (reproducible)

1. Fetch the seven files above at the pinned commit. Check each git blob SHA.
2. Select the `testGroups` with `parameterSet` "ML-DSA-44":
   - keyGen: exactly tgId 1, 25 tests;
   - sigGen: `signatureInterface` "external" with `preHash` "pure", exactly tgId 1 (deterministic, 15 tests) and tgId 13 (hedged, 15 tests);
   - sigVer: same filter, exactly tgId 1, 15 tests.
3. For each selected record, in source order, emit one line (single spaces, lowercase hex, `-` = empty field). Expected values come from `expectedResults.json`, matched by `tcId`.
   - `K tgId tcId seed SHA3-256(pk) SHA3-256(sk)`
   - `S tgId tcId sk message context rnd|- SHA3-256(signature)` (`-` for deterministic records, which carry no rnd)
   - `V tgId tcId pk message context signature 1|0`
4. Append `E <record count>`, terminate every line with `\n`, and split the text into pieces.

The joined text must hash to the SHA-256 above.

## Selection and rationale

All 25 keyGen records are kept: a seed and two digests cost 96 bytes per record. For sigGen and sigVer, a representative subset covers every source group and the boundary inputs present in it. The pinned groups are the same 70 records (25 keyGen, 15 + 15 sigGen, 15 sigVer) that the implementation passed in full during development. Embedding the other 30 in the same form would add about 450 KB of hex for little extra coverage.

| Record | Message / context bytes | Why it is included |
|---|---|---|
| sigGen tg1 tc2 (deterministic) | 570 / 202 | most rejection-loop attempts in tg1 (7) |
| sigGen tg1 tc6 (deterministic) | 1 / 237 | shortest message |
| sigGen tg1 tc8 (deterministic) | 4608 / 0 | empty context |
| sigGen tg1 tc12 (deterministic) | 1051 / 255 | maximum context length |
| sigGen tg1 tc15 (deterministic) | 8192 / 175 | longest message |
| sigGen tg13 tc182 (hedged) | 1 / 116 | shortest message; accepted on the first attempt |
| sigGen tg13 tc188 (hedged) | 8192 / 139 | longest message; most attempts overall (11) |
| sigGen tg13 tc189 (hedged) | 2252 / 255 | maximum context length; first attempt |
| sigGen tg13 tc194 (hedged) | 6393 / 0 | empty context |
| sigVer tc3 (valid) | 1268 / 255 | valid signature; maximum context length |
| sigVer tc7 (valid) | 4193 / 248 | second valid signature |
| sigVer tc4 (invalid) | 3316 / 180 | "modified message" |
| sigVer tc6 (invalid) | 6142 / 0 | "modified signature - commitment"; empty context |
| sigVer tc11 (invalid) | 18 / 73 | "modified signature - z" |
| sigVer tc12 (invalid) | 1 / 183 | "modified signature - hint"; shortest message |

- The attempt counts come from this library's signer (`fio___mldsa_sign`), not from the source data.
- Every sigVer failure reason in the source group is represented.
- Not embedded:
  - sigGen tg1 tcIds 1, 3, 4, 5, 7, 9, 10, 11, 13, 14;
  - sigGen tg13 tcIds 181, 183, 184, 185, 186, 187, 190, 191, 192, 193, 195;
  - sigVer tcIds 1, 2, 5, 8, 9, 10, 13, 14, 15.

## NIST notice (entire, verbatim)

The README "License" section at the pinned commit, reproduced byte for byte. The header of `mldsa44-fixtures.h` carries the same text, re-wrapped only.

```text
NIST-developed software is provided by NIST as a public service. You may use, copy, and distribute copies of the software in any medium, provided that you keep intact this entire notice. You may improve, modify, and create derivative works of the software or any portion of the software, and you may copy and distribute such modifications or works. Modified works should carry a notice stating that you changed the software and should note the date and nature of any such change. Please explicitly acknowledge the National Institute of Standards and Technology as the source of the software. 

NIST-developed software is expressly provided "AS IS." NIST MAKES NO WARRANTY OF ANY KIND, EXPRESS, IMPLIED, IN FACT, OR ARISING BY OPERATION OF LAW, INCLUDING, WITHOUT LIMITATION, THE IMPLIED WARRANTY OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE, NON-INFRINGEMENT, AND DATA ACCURACY. NIST NEITHER REPRESENTS NOR WARRANTS THAT THE OPERATION OF THE SOFTWARE WILL BE UNINTERRUPTED OR ERROR-FREE, OR THAT ANY DEFECTS WILL BE CORRECTED. NIST DOES NOT WARRANT OR MAKE ANY REPRESENTATIONS REGARDING THE USE OF THE SOFTWARE OR THE RESULTS THEREOF, INCLUDING BUT NOT LIMITED TO THE CORRECTNESS, ACCURACY, RELIABILITY, OR USEFULNESS OF THE SOFTWARE.

You are solely responsible for determining the appropriateness of using and distributing the software and you assume all risks associated with its use, including but not limited to the risks and costs of program errors, compliance with applicable laws, damage to or loss of data, programs or equipment, and the unavailability or interruption of operation. This software is not intended to be used in any situation where a failure could cause risk of injury or damage to property. The software developed by NIST employees is not subject to copyright protection within the United States.
```

For context only (not part of the notice), the README "Contributions" section at the same commit says:

> Contributions to the project via PRs, especially to address known issues, are helpful. There is a process for NIST to accept public PRs. Any code contributed to the project will be treated as from NIST with the same license agreement. If you are preparing a larger PR to the project, please reach out to the team to ensure it is not something we are already working on.
