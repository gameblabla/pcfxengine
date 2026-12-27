/* Results of pcfxemu, written by tests/hwtest.py --write */
static const u32 ref[] = {
  0x00000000,	/* A01 VRAM */
  0x913957C7,	/* A02 steps */
  0x22476F8C,	/* A03 in turn */
  0xC246E9D6,	/* A04 bytes */
  0x12345678,	/* A05 $8000 */
  0x00123400,	/* A43 written */
  0x56000078,	/* A44 written */
  0x12340000,	/* A45 read */
  0x00000000,	/* A46 read */
  0x00000449,	/* A06 wr off */
  0x000004D2,	/* A07 wr display */
  0x00000449,	/* A08 wr VBlank */
  0x000006A7,	/* A09 rd off */
  0x000006A7,	/* A10 rd display */
  0x000006A7,	/* A11 rd VBlank */
  0x00150015,	/* A12 RCR 40 */
  0x00160016,	/* A13 RCR 41 */
  0x00750075,	/* A14 RCR A0 */
  0x01040104,	/* A15 RCR 12F */
  0x000E000E,	/* A16 RCR 140 */
  0xFFFFFFFF,	/* A17 RCR 3F */
  0x01060106,	/* A18 VBlank 0 */
  0x00150015,	/* A19 VBlank 1 */
  0x01040104,	/* A20 VBlank 2 */
  0x00F20000,	/* A21 VBlank 3 */
  0x00FC00FC,	/* A22 VBlank 4 */
  0x00E400E4,	/* A23 VBlank 5 */
  0x00000000,	/* A24 VBlank 6 */
  0x00000000,	/* A25 flags off */
  0x00000024,	/* A26 flags on */
  0x00000000,	/* A27 RCR 2 bef. */
  0x00000000,	/* A28 RCR 1 bef. */
  0x00000000,	/* A29 RCR same */
  0x45284EAE,	/* A30 DMA + + */
  0x00000893,	/* A31 its ticks */
  0x44E9965E,	/* A32 DMA - + */
  0x2D69F20B,	/* A33 DMA + - */
  0xF393CBF9,	/* A34 DMA - - */
  0x2FB86BD5,	/* A35 DMA displ. */
  0x00004C0F,	/* A36 its ticks */
  0x000800F0,	/* A37 SATB auto */
  0x000800F0,	/* A38 SATB once */
  0x0048FFFF,	/* A39 collision */
  0x0048FFFF,	/* A40 16 sprites */
  0x00480047,	/* A41 17 sprites */
  0x0002EBE6,	/* A42 8 fields */
  0x00000000,	/* B01 VRAM */
  0x913957C7,	/* B02 steps */
  0x22476F8C,	/* B03 in turn */
  0xC246E9D6,	/* B04 bytes */
  0x12345678,	/* B05 $8000 */
  0x00150015,	/* B12 RCR 40 */
  0x00750075,	/* B14 RCR A0 */
  0x01060106,	/* B18 VBlank 0 */
  0x00150015,	/* B19 VBlank 1 */
  0x45284EAE,	/* B30 DMA + + */
  0x00000896,	/* B31 its ticks */
  0x000800F0,	/* B37 SATB auto */
  0x0048FFFF,	/* B39 collision */
  0x00480047,	/* B41 17 sprites */
  0x00000000,	/* E01 palette */
  0x01060000,	/* E02 lines */
  0x01060000,	/* E03 last,first */
  0x0000238C,	/* E04 100 lines */
  0x00CB00CA,	/* E05 display */
  0x00000000,	/* E06 fields */
  0x00000DBF,	/* T01 period 204 */
  0x00003816,	/* T02 period 50 */
  0x000000C8,	/* T03 counter */
  0x00000061,	/* T04 control */
  0x00440400,	/* I01 masked */
  0x000A007A,	/* I02 raster */
  0x00000002,	/* C01 changed, 3 */
  0x02000000,	/* C14 place */
  0x00010100,	/* C15 version */
  0x00000002,	/* C02 changed,128 */
  0x02000000,	/* C16 place */
  0x00010100,	/* C17 version */
  0x0F070301,	/* C18 clear 16 */
  0x07070301,	/* C19 clear 125 */
  0xFFFF0000,	/* C20 no clear */
  0x007F0080,	/* C21 all */
  0xFFFF0000,	/* C22 ZFighter */
  0xFFFF0000,	/* C23 off, on */
  0xFFFF0000,	/* C24 FFFF8001 */
  0xFFFF0000,	/* C25 FFFF8003 */
  0xFFFF0000,	/* C26 from 128 */
  0xFFFF0000,	/* C27 4095, 1 */
  0xFFFF0000,	/* C28 130, 4 */
  0x007F0080,	/* C29 0, 4095 */
  0x00000A73,	/* C03 nop */
  0x00000B84,	/* C04 load */
  0x00000BB0,	/* C05 store */
  0x000017FE,	/* C06 div */
  0x000014DF,	/* C07 mul */
  0x00000DB4,	/* C08 in 400 */
  0x00000DB4,	/* C09 in 300 */
  0x00000DB4,	/* C10 in 602 */
  0x00000752,	/* C11 out 500 */
  0x0000065E,	/* C12 no cache */
  0x00000000,	/* N01 NMI ld.w */
  0x00000000,	/* N02 NMI ld.h */
  0x00000000,	/* N03 2 pages */
  0x00000000,	/* N04 with timer */
  0x00000000,	/* N05 aligned */
  0x00000000,	/* N06 one, by 1 */
  0x00000000,	/* N07 one, by 2 */
  0x00000000,	/* N08 one, by 3 */
  0x00000000,	/* N09 as rt_stx */
  0x00000000,	/* N10 after st.b */
  0x00000000,	/* N11 two */
  0x00000000,	/* N12 one, by 0 */
  0x00000000,	/* K01 KRAM */
  0x00000000,	/* K02 with timer */
  0x00000898,	/* K03 write */
  0x0000115A,	/* K04 read */
  0x00000003,	/* K05 ADPCM */
  0x0002D6D4,	/* K06 to half */
  0x0005AED6,	/* K07 to end */
  0x00000103,	/* D01 tracks */
  0x00020E03,	/* D02 data,music */
  0x00000000,	/* D03 ready x64 */
  0x0000105A,	/* D04 us to BSY */
  0x0000001F,	/* D05 to COMMAND */
  0x000002FA,	/* D06 6 bytes */
  0x00002B2F,	/* D07 to STATUS */
  0x0000003F,	/* D08 to MESSAGE */
  0x000000B4,	/* D09 to free */
  0x00000921,	/* D51 mean BSY */
  0x0000001A,	/* D52 COMMAND */
  0x000002DE,	/* D53 6 bytes */
  0x00002B2D,	/* D54 STATUS */
  0x0000003E,	/* D55 MESSAGE */
  0x00000099,	/* D56 free */
  0x00000000,	/* D10 SEL held */
  0x00000000,	/* D11 slow bytes */
  0x00000000,	/* D12 slow stat. */
  0x00000000,	/* D13 slow mess. */
  0x00000000,	/* D14 SEL 50us */
  0x00000000,	/* D15 SEL 2ms */
  0x00000000,	/* D16 SEL 20ms */
  0x00000000,	/* D17 reset */
  0x0000003F,	/* D18 its fields */
  0x00000000,	/* D20 read 1 */
  0x00000022,	/* D21 its fields */
  0x00000000,	/* D22 read 32 */
  0x00000018,	/* D23 its fields */
  0x00000000,	/* D24 same data */
  0x00000000,	/* D25 with timer */
  0x00000000,	/* D30 D8 scene */
  0x0000002E,	/* D31 its fields */
  0x00000000,	/* D32 with timer */
  0x00000000,	/* D33 slow polls */
  0x00000000,	/* D34 read ahead */
  0x00000000,	/* D35 D8 plays */
  0x0000002F,	/* D36 its fields */
  0x00000009,	/* D37 music ends */
  0x00000009,	/* D38 with timer */
  0x00000000,	/* D40 mix */
  0x00000000,	/* D41 with timer */
  0x00000000,	/* D42 slow polls */
  0x00000000,	/* D43 both */
};
