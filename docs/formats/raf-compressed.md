# Compressed sensor data of Fujifilm (RAF): lossless and lossy

Written on 2026-12-24 by the describing agent of package B2 in `../raw-formats-plan.md`. It holds facts about the file format, in our own words, so that
a decoder can be written without seeing another one. All numbers are decimal unless they start with 0x. Divisions of whole numbers round down.

**Sources.** They were read for the facts only; no code, names or comments were taken over.

| Source | Licence | Covers |
|---|---|---|
| LibRaw 0.22.2, `src/decoders/fuji_compressed.cpp` (Alexey Danilchenko, Alex Tutubalin) | LGPL 2.1 or CDDL 1.0 | lossless and lossy |
| RawSpeed, branch `develop`, `FujiDecompressor.cpp` and `RafDecoder.cpp` (Danilchenko, Tutubalin, Müssel, Lebedev and others) | LGPL 2.1 or later | lossless only |

Section 9 says what was proved with real files, and with which.

## 1. The idea in short

- The picture is cut into upright stripes of 768 pixels. Each stripe is a bit stream of its own.
- A stripe is coded in bands of 6 raw rows. In a band the samples are sorted by colour into 12 lines, and each value is predicted from neighbours of the
  same colour.
- The difference to the prediction is stored with a Golomb-Rice code. Its parameter comes from counters that learn while decoding.
- The coder is a close relative of JPEG-LS (ITU-T T.87): the same thresholds, start values, halving and limited code length. The predictor and the order
  of the samples are different, there is no run mode and no bias correction. This is an observation; nothing of T.87 is needed to decode.
- Lossy means that the difference is divided by an odd step. The step can change with each band and stripe.

## 2. Where the data is

1. The RAF header is big endian. The four bytes at 100 are the file offset of the sensor block, the four bytes at 104 its length.
2. The sensor block starts with a small TIFF, little endian in all files seen (`II*\0`). Follow the byte order mark. Its first directory has the tag
   0xF000, whose value is the offset of a second directory.
3. In the second directory: 0xF001 width, 0xF002 height, 0xF003 bits, 0xF007 offset of the pixel data, 0xF008 its length in bytes. All offsets inside
   the TIFF count from the start of the sensor block. The offset of the pixel data was 2048 in all files seen.
4. No tag of the TIFF tells whether the data is compressed. The RAF header does: the four bytes at 108 are 0 for uncompressed, 2 for lossless and 3 for lossy
   data in all files seen (24 files of 19 cameras). Compressed data starts with the header of section 3. Accept it only when **all** checks of section 3
   hold, since uncompressed samples could have the same first two bytes. Uncompressed data also has at least width x height x bits / 8 bytes.

## 3. Header, table of stripes, table of steps

The header has 16 bytes and is **big endian**, also when the TIFF around it is little endian.

| Byte | Size | Meaning | Allowed |
|---|---|---|---|
| 0 | 2 | signature | 0x4953 (the letters `IS`) |
| 2 | 1 | 1 = lossless, 0 = lossy | 0, 1 |
| 3 | 1 | colour filter: 16 = X-Trans, 0 = Bayer | 0, 16 |
| 4 | 1 | bits per sample, called B below | 12, 14, 16 |
| 5 | 2 | height of the raw picture | 6 to 16386, a multiple of 6 |
| 7 | 2 | width rounded up to whole stripes | stripes x 768, less than 768 above the width |
| 9 | 2 | width of the raw picture | 768 to 12288, a multiple of 24 |
| 11 | 2 | width of a stripe | 768 |
| 13 | 1 | number of stripes, called S | 1 to 16, equal to rounded width / 768 |
| 14 | 2 | number of bands, called N | height / 6 |

Width, height and bits are also in the TIFF and must be equal there.

After the header, without gaps:

1. **Sizes of the stripes:** S numbers of 4 bytes, big endian, each the bytes of one stripe. Then zero bytes until the length of this table is a
   multiple of 16. So the table takes (4 x S + 15) / 16 x 16 bytes.
2. **Steps, only in lossy files:** for each stripe, from left to right, one byte for each band from top to bottom, then filling up to a multiple of 16. So the
   table takes S x ((N + 15) / 16 x 16) bytes. The byte is called b below. A lossless file has no such table; use b = 0 everywhere.
3. **The stripes**, from left to right, one directly after the other. The first starts at 16 + table of sizes + table of steps. In the files seen each size is
   a multiple of 16, and the last stripe ends exactly at the end of the pixel data.

## 4. From stripes to pixels

### 4.1 Stripes and bands

Stripe s covers the raw columns from 768 x s. All stripes but the last are 768 columns wide in the picture. The last one is narrower when the width is no multiple
of 768, **but its bit stream still holds 768 columns**: decode all of them, and do not store what lies right of the picture.

Band n covers the raw rows 6n to 6n + 5. All bands of a stripe are in one bit stream, from top to bottom, without alignment between them.

### 4.2 Lines

A band has 12 lines: three red (R1, R2, R3), six green (G1 to G6) and three blue (B1, B2, B3). A line has L places, numbered from 0:

- Bayer: L = 384. X-Trans: L = 512.

Raw row r of the band (0 to 5) takes its green samples from line G(r + 1), its red ones from line R(r / 2 + 1) and its blue ones from B(r / 2 + 1), rounded down. So a
red or blue line serves two raw rows. The place in the line follows from the column x inside the stripe:

- **Bayer:** place = x / 2. The filter must be R G / G B, counted from the corner of the whole raw picture.
- **X-Trans:** with x = 3q + m (m is 0, 1 or 2): place = 2q when m is 0, and 2q + 1 when m is 1 or 2. The filter must be this one, counted from the corner of the
  whole raw picture (not of the crop):

| Row | Columns 0 to 5 |
|---|---|
| 0 | G G R G G B |
| 1 | G G B G G R |
| 2 | B R G R B G |
| 3 | G G B G G R |
| 4 | G G R G G B |
| 5 | R B G B R G |

Both filters start anew in each stripe and band without a shift, because 768 and 6 are multiples of their size. Refuse files with another arrangement: the sources
know of none.

### 4.3 Places without a code (X-Trans only)

A band of a stripe has 4608 pixels. For Bayer that is 12 x 384, so each place is a pixel. For X-Trans there are 12 x 512 = 6144 places, and 1536 of them are no pixel.
These are always at even places. They have no code in the bit stream, but **they get a value** (the prediction of section 5.2 alone), because later places use them
as neighbours.

| Line | Even places without a code |
|---|---|
| R1, B1, G3, G6 | all even places |
| R2, B3 | places 0, 4, 8, ... |
| B2, R3 | places 2, 6, 10, ... |
| G1, G2, G4, G5 | none |

Odd places always have a code.

### 4.4 Order in the bit stream

A band is decoded in six passes of two lines each. Each pass uses one of three sets of counters (section 7):

| Pass | First line | Second line | Counters |
|---|---|---|---|
| 1 | R1 | G1 | A |
| 2 | G2 | B1 | B |
| 3 | R2 | G3 | C |
| 4 | G4 | B2 | A |
| 5 | R3 | G5 | B |
| 6 | G6 | B3 | C |

Inside a pass the two lines are interleaved, and the even places run ahead of the odd ones. For step i = 0, 1, 2, ... to L / 2 + 3:

1. If i is below L / 2: place 2i of the first line, then place 2i of the second line.
2. If i is 4 or more: place 2(i - 4) + 1 of the first line, then place 2(i - 4) + 1 of the second line.

So the first codes are the even places 0, 2, 4, 6, 8 of both lines, then the odd place 1 of both, then even 10, odd 3, and so on. At the end the last four odd places follow alone.
Places without a code are computed at their turn and take no bits.

## 5. Prediction

### 5.1 Neighbours and borders

Think of the lines of one colour as one long sequence through the whole stripe: R1, R2, R3 of band 0, then R1, R2, R3 of band 1, and so on; the same for green and blue. "The line
above" is the one before in this sequence, across the border of two bands, and "two above" the one before that. Bands therefore depend on each other. Stripes do not: nothing is
taken from the stripe on the left.

For the line k and the place p, neighbours outside of the line or the stripe are:

- **Above the first line of a colour:** all values are 0, also outside its ends.
- **Left of place 0** in line k: the value of place 0 in line k - 1.
- **Right of place L - 1** in line k: the value of place L - 1 in line k - 1.

The rule holds for any line, so the place left of the line above takes its value from two lines above. It is enough to keep one extra place at each end of each line, and to fill both
when the line before is complete.

### 5.2 Even places

Neighbours: N is above, NW above and one to the left, NE above and one to the right, NN two above (the same place).

1. Compute three distances to N: w = |NW - N|, t = |NN - N|, e = |NE - N|.
2. Leave out the neighbour that is alone the farthest:
   - w larger than t and larger than e: prediction = (NN + NE + 2N) / 4
   - otherwise, e larger than w and larger than t: prediction = (NN + NW + 2N) / 4
   - in all other cases, also when two are equally far: prediction = (NW + NE + 2N) / 4
3. The two differences for the choice of the counter (section 6) are: first **N - NN**, second **NW - N**.

### 5.3 Odd places

Neighbours: W and E are the even places left and right in the same line (already decoded, that is why the even places run ahead), N above, NW and NE above to the left and right.

1. If N is larger than both NW and NE, or smaller than both: prediction = (W + E + 2N) / 4.
2. Otherwise: prediction = (W + E) / 2.
3. The two differences are: first **N - NW**, second **NW - W**.

For the last place, L - 1, E is the place right of the line (section 5.1).

## 6. Steps, thresholds and the choice of the counter

### 6.1 Numbers that follow from the bits and the step

M = 2^B - 1 is the largest sample. For a step byte b:

| Name | Formula |
|---|---|
| Width of a step, D | 2b + 1 |
| Number of codes, C | (M + 2b) / (2b + 1) + 1 |
| Bits of a long code, K | the smallest K with 2^K >= C |
| Most zeros of a short code, Z | 4B - K - 1 (section 8) |
| Start of a sum, A0 | the larger of 2 and (C + 32) / 64 |
| Thresholds | T1 = 3b + 18, T2 = 5b + 67, T3 = 7b + 276 |

For b = 0, which is every lossless file:

| B | M | C | K | Z | A0 | T1, T2, T3 |
|---|---|---|---|---|---|---|
| 12 | 4095 | 4096 | 12 | 35 | 64 | 18, 67, 276 |
| 14 | 16383 | 16384 | 14 | 41 | 256 | 18, 67, 276 |
| 16 | 65535 | 65536 | 16 | 47 | 1024 | 18, 67, 276 |

The thresholds do not depend on the bits. (The source limits them to M, but with 12 bits or more and b up to 255 the largest is 2061, so this never happens.)

### 6.2 Level of a difference

A difference d becomes a level from -4 to 4. Its size is, with a = |d|:

- 0 when a <= b
- 1 when a > b and a < T1
- 2 when T1 <= a < T2
- 3 when T2 <= a < T3
- 4 when a >= T3

The level has the sign of d.

### 6.3 Main counters

The context is 9 x (level of the first difference) + (level of the second difference), from -40 to 40. Its absolute value, 0 to 40, chooses the counter. A **negative context turns the sign** of the decoded
difference (section 8).

### 6.4 Smooth places, only in lossy files

When both differences are small, the lossy coder uses a finer step than b. Let s be the sum of the absolute values of the two differences. For even places s = t + w, for odd places s = |N - NW| + |NW - W|.
Take the first line of this table whose two conditions hold. If none does, use b, the thresholds of b and the main counters.

| Group | Condition on b | Condition on s | Step byte used instead of b |
|---|---|---|---|
| 0 | b >= 1 | s <= 5 | 0 |
| 1 | b >= 2 | s <= 6 | 1 |
| 2 | b >= 3 | s <= 7 | 2 |

With b = 0 no group is ever used, so such a band is coded without loss, like in a lossless file.

In a group all numbers of section 6.1 are those of the step byte in the last column (0, 1 or 2), and the context is 3 x (first level) + (second level). Since the differences are so small, the levels are only -1, 0 or 1: 0 when
|d| is not above the step byte. The absolute value of the context is 0 to 4, so a group has five counters. The sign works as in 6.3.

The numbers of the three groups:

| B | Step byte | D | C | K | Z | A0 |
|---|---|---|---|---|---|---|
| 12 | 0 | 1 | 4096 | 12 | 35 | 64 |
| 12 | 1 | 3 | 1366 | 11 | 36 | 21 |
| 12 | 2 | 5 | 820 | 10 | 37 | 13 |
| 14 | 0 | 1 | 16384 | 14 | 41 | 256 |
| 14 | 1 | 3 | 5462 | 13 | 42 | 85 |
| 14 | 2 | 5 | 3278 | 12 | 43 | 51 |
| 16 | 0 | 1 | 65536 | 16 | 47 | 1024 |
| 16 | 1 | 3 | 21846 | 15 | 48 | 341 |
| 16 | 2 | 5 | 13108 | 14 | 49 | 205 |

## 7. Counters

1. A counter is a pair: a sum, which starts at A0, and a number, which starts at 1.
2. There are six separate tables: sets A, B and C of section 4.4, and in each set one for even and one for odd places. The two lines of a pass share the tables, in the order in which their places are decoded.
3. Each table has 41 main counters. In lossy files it also has the 3 x 5 counters of the groups of section 6.4.
4. **When they start again:**
   - Every stripe starts with fresh counters.
   - Lossless: they then live to the end of the stripe.
   - Lossy, main counters: all six tables of 41 go back to their start (with A0 of the new b) at each band whose b differs from that of the band above in the same stripe. When b stays the same they go on.
   - Lossy, counters of the groups: they start once in each stripe, with A0 of their own step byte, and are not touched when b changes.
5. After each code the used counter learns, in this order:
   1. sum = sum + |q|, where q is the decoded number of section 8, before it is multiplied with the step
   2. if the number is 64: halve the sum and the number, rounding down (the number becomes 32)
   3. number = number + 1

## 8. Decoding one place

Bits are read from the highest to the lowest of each byte, bytes in the order of the file.

1. Compute the prediction P and the two differences (section 5). A place without a code gets P, and nothing else happens.
2. Choose the step, its numbers and the counter (section 6). Call the step byte used here c (it is b, or 0, 1, 2 in a group).
3. Find n, the number of low bits: the smallest n from 0 with number x 2^n >= sum. It is at most 15: when 15 is not enough either, n is 15.
4. Count the 0 bits before the next 1 bit; call their number z. The 1 bit is read too.
5. **Short code,** if z < Z: read n bits as a number v; the code is u = z x 2^n + v. With n = 0 nothing is read and v is 0.
6. **Long code,** otherwise: read K bits as a number v; the code is u = v + 1. The value of n is not used.
7. u must be below C. A larger one means damaged data.
8. Signed number: q = u / 2 when u is even, q = -(u / 2) - 1 when u is odd. So 0, 1, 2, 3, 4 mean 0, -1, 1, -2, 2.
9. Let the counter learn (section 7, point 5), with |q|.
10. X = P + q x D, or P - q x D when the context is negative. D is 2c + 1.
11. Wrap around, at most once: if X < -c, add C x D. Otherwise, if X > M + c, subtract C x D.
12. Clamp X to 0 to M. That is the value of the place, for the picture and as a neighbour.

In a lossless file c is 0 and D is 1, so points 10 to 12 are a sum modulo 2^B.

At the end of the last band of the stripe some bits are left over; they are ignored.

## 9. What was proved

A throwaway decoder was written from this note alone and compared with LibRaw 0.22.2 (through rawpy 0.28.0). **All samples of the whole raw pictures are identical**, at the first
try, so the rules of sections 3 to 8 were not changed afterwards. The files are CC0 samples of raw.pixls.us:

| Number | Camera | Kind | Size | Stripes | Step bytes b |
|---|---|---|---|---|---|
| 2783 | X-T3 | X-Trans, 14 bits, lossless | 6384 x 4182 | 9 | - |
| 6009 | X-H2S | X-Trans, 14 bits, lossy | 6336 x 4188 | 9 | 0 to 10 |
| 4495 | GFX100S | Bayer, 16 bits, lossless | 11808 x 8754 | 16 | - |
| 4503 | GFX100S | Bayer, 16 bits, lossy | 11808 x 8754 | 16 | 0 to 184 |

These files use every rule of the coder: long codes, all three groups, b that changes and b that stays, wrap-around (also in a lossy file), clamping, and a last stripe that is
narrower than its data (240, 192 and 288 columns). In all four:

- the last stripe ends exactly at the end of the pixel data, and no stripe reads beyond its size
- after the last code of a stripe 0 to 127 bits are left, all 0
- a long code always has exactly Z zeros, never more, and no code u reaches C

SHA-256 of the raw pictures (rows from top to bottom, whole raw width, two bytes for each sample, little endian):

| Number | SHA-256 |
|---|---|
| 2783 | 29944471c92a44641288289ac25b0d1309457edcf0e810cbc7cf50ff515038a4 |
| 6009 | b5d3881b46d8f29e9e248e95c7b1cd5c6d5a5cf36f5b873326922d0370e99f6e |
| 4495 | 901ad4417bd29286a3c698737c8b17789c89ec34944bf16d4f4c4a5e2dc11b02 |
| 4503 | 105510527dbdd169e6eb943e2c6d13181a04f280ec79ce756ded86c12a0f01cd |

**Later the same day** the decoder of `rawdecode` was written from this note, without seeing another one. The four files above and these seven are identical with LibRaw 0.22.2. No rule had
to be corrected:

| Number | Camera | Kind | Stripes |
|---|---|---|---|
| 865 | X-T2 | X-Trans, 14 bits, lossless | 8 |
| 6122, 6123 | X-T5 | X-Trans, 14 bits, lossless and lossy | 11 |
| 7302 | X100VI | X-Trans, 14 bits, lossy | 11 |
| 8771 | X-T30 III | X-Trans, 14 bits, lossy | 9 |
| 1435 | GFX 50S | Bayer, 14 bits, lossless | 12 |
| 5004 | GFX50S II | Bayer, 14 bits, lossy | 12 |

So are four synthetic files of 2 stripes with random bits, one for each kind (`makeCompressedRaf()` in the tests of `rawio`).

**A first check for a new decoder.** Raw rows 0 to 4 of number 2783 are black, so its first stripe starts with codes whose q is 0. The first ten codes belong to these places, and
read this many low bits n: G1 places 0, 2, 4, 6, 8: 8, 7, 7, 6, 6. R1 place 1: 8. G1 place 1: 7. G1 place 10: 6. R1 place 3: 7. G1 place 3: 6. Raw row 5 is the first with a
picture; it starts with 2233 2268 3331 2275 2229 3353.

**Not proved:**

- **12 bits.** No such file is known. The numbers for 12 bits follow from the formulas, and RawSpeed refuses such files. Suggestion: refuse them too until one appears.
- A step byte above 184 in a real file. A synthetic one with 255 is identical.
- Another colour filter at the corner of the raw picture.

## 10. For a fast and safe decoder

### 10.1 Threads and speed

- **Only the stripes are independent.** Their places are known from the table of sizes, and each writes its own columns, so they can run on threads without locks. There are 9 stripes for
  26 megapixels and 16 for 102. Inside a stripe nothing can start in the middle: the counters, the lines above and the place in the bit stream all come from what was decoded before.
- Each stripe holds the same number of codes (4608 for each band), also the narrow last one. So the time is similar, a little less for the narrow one, and the shortest total is that of one stripe times the number of
  stripes for each thread. With 9 stripes, 8 threads need as long as 5.
- The tables of steps of all stripes can be read before any stripe is decoded.
- No code of undamaged data is longer than 4B bits (56 or 64), since n is always below K there. One window of 64 bits is enough for a code.
- The numbers of section 6.1 are needed for at most 256 values of b. In a band they are constant, apart from the three groups.
- A table for the levels only needs differences up to T3 (276 for b = 0, at most 2061); all larger ones have level 4. That is much smaller than one entry for each possible difference.
- A stripe needs the lines of one band and the last two of each colour before it: 18 lines of L + 2 places. They fit into the first or second cache.
- The test decoder, which reads single bits and is not made for speed, took 0.7 s for 26 megapixels and 1.8 s for 102, on 3 threads beside other work.

### 10.2 Checks against damaged files

1. The header: all conditions of section 3, and width, height and bits equal to the TIFF. Do this before any memory is taken.
2. The pixel data must lie inside the file. The header and both tables must fit into it.
3. Add the sizes of the stripes with 64 bits. Each stripe must end inside the pixel data.
4. A stripe needs at least 1 bit for each code, so its size must be at least 576 x N bytes. A smaller one is damaged, and this also keeps a tiny file from asking for a huge picture.
5. **Zeros in the bit stream:** stop counting at Z. More zeros than Z are an error (LibRaw accepts them, but no file has them). Without a limit, a stripe full of zeros is one endless code.
6. **End of the stripe:** never read bytes behind it, also not of the next stripe. Give zeros and remember it, and report an error when a code used bits behind the end. Looking ahead is
   no error, since the last code may end with the last bit.
7. **u not below C:** an error. With this check |q| is at most C / 2, a sum stays below 2^22, and all values fit into 32 bits. Without it, u can reach about 2^21 and the sum grows, so use
   arithmetic whose overflow is harmless.
8. Limit n to 15 as in section 8. Undamaged data does not need the limit.
9. The place of the counter is below 41, or below 5 in a group. This follows from the rules and needs no check while decoding.
10. All loops follow from the header alone: bands, passes, steps. Only the counting of zeros depends on the data.

A damaged stripe does not harm the others. In a stripe everything after the damage is wrong.

### 10.3 Largest sizes

12288 x 16386 samples from the limits of the header; 11808 x 8754 in the largest camera known. One stripe of the lossless GFX100S file has up to 8.9 MB.
