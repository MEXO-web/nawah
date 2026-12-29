# Production bytes as the reference: the 55 files reconciled

Committed 2026-12-29. The repository held a different copy of these 55 files than the
live site. The live production bytes were taken as the reference and copied in unchanged.
Nothing was re-encoded or edited on the way in, and production was not touched.

Why production is the reference is measured per file, not assumed from dates:
- 17 of the 19 models carry exactly +16 vertices over the repo copies, 0 missing, 0 moved,
  all 16 in the same box (a base strip under the side walls) - the same fix as b10-plaster.
- road-20.glb: same corners and normals; production tiles the asphalt UV 1.4 x 5 instead
  of stretching it once.
- pavement-20.glb: the repository copy is invalid (24 vertices, indices up to 63).
  Production's copy is valid.
- 29 of the 35 textures are pixel-identical (PSNR infinite); only the encoding differs.
- 6 JPEGs differ: three at 39.3-40.0 dB, three at 33.9-35.6 dB. The largest differences
  were inspected side by side: the loss sits on high-contrast edges (JPEG ringing).

Verification after upload: every one of the 55 was read back from raw.githubusercontent
and its sha256 matched the production value. The parity rule then moved all 55 from
'changed' to 'same' (same 43 -> 98, changed 59 -> 4).

The four files still listed as changed are the four assets whose corrected versions were
committed on 2026-12-28; production still holds their older bytes, and the engine serves
the corrected ones from memory.

# جدول مقارنة الـ55 ملف — الحيّ ضد الريبو

قياس فقط. مفيش قرار بأي نسخة مرجعية، ومفيش لمسة على أي ملف في أي مكان.

**مصدر الأرقام:** الحيّ = `isla-web@gh-pages` الحالي (وقراءة `fetch` من داخل الصفحة الحيّة أثبتت إن الـ55 بيتخدّموا من القرص، مفيش موديول بيغطيهم). الريبو = `MEXO-web/nawah@main` عند `1e07c1e`.

**الإجمالي:** الحيّ 8,686,216 بايت · الريبو 10,505,236 بايت · الفرق 1,819,020 بايت.


## موديلات الحزم (scenes/packed/models) — 17 ملف

| المسار | الحيّ بايت | sha256 الحيّ | الريبو بايت | sha256 الريبو | الفرق | محتوى الحيّ | محتوى الريبو |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `scenes/packed/models/b00-brick-far.glb` | 145,120 | `7d99aaeac1e54bd7050cbfc3244a340dd894642a0e12dfd290fead04c734539f` | 141,684 | `079557ef320cff221e199f9e48f68f8494cafea24a359b0be2bd4ff502a7f4b5` | +3436 | n1/p21/m26/t1794 | n1/p19/m24/t1774 |
| `scenes/packed/models/b01-plaster-far.glb` | 71,596 | `8cbf4f123eedc91169984236f62951807b6dc096eabf857eb212f9de6da0b5c0` | 68,184 | `8b53d1d9282a36533dfac56853906cb46e6bb6aeef64d5aa6856c9ab140dab5f` | +3412 | n1/p16/m25/t792 | n1/p14/m23/t772 |
| `scenes/packed/models/b01-plaster.glb` | 69,996 | `b9dc1c08c9c408c4e8601b3254e5b74f0c68d799d4013367432ed004ff80abf5` | 66,584 | `5dacfc365bb2a4b6f495f9f0d4aa299469e8c7d2ba5311737437403e41d416cc` | +3412 | n1/p16/m25/t770 | n1/p14/m23/t750 |
| `scenes/packed/models/b02-stone.glb` | 175,776 | `5c9265359a7638d8b1c4e132c9854c1bdf34c2bfc46b1750a51e60f0414ee76d` | 172,496 | `8aafc68020a96cce141ee48b2adf9386b2cc7380096d7b06fac6063631fcbc55` | +3280 | n1/p22/m26/t2220 | n1/p20/m24/t2200 |
| `scenes/packed/models/b03-brick-far.glb` | 112,292 | `efbf5e2f653d486ad79eeef4f07ef8ceb373e5b9aebef7b30ddefd8e7eb80a76` | 108,864 | `828a4d46460770112384bd0a2026f484dab873454e2eaa82e19685b2c6829a12` | +3428 | n1/p21/m26/t1326 | n1/p19/m24/t1306 |
| `scenes/packed/models/b03-brick.glb` | 114,164 | `90234af921101632370fa239a99b269142443c0e90bc6be44e37a557c5cb3151` | 110,732 | `bda2f631a2a4a9372a3b6ccc383e9928ff69d0dd6d9cb2181d7b95ecd1779584` | +3432 | n1/p22/m26/t1344 | n1/p20/m24/t1324 |
| `scenes/packed/models/b04-plaster-far.glb` | 142,912 | `940becc2d36be130e0b4714aa90273eddc2eb6253df19555c52d3c62d3f287d0` | 139,516 | `12e4c927095920a7ec2c3c69d92260d0dabe2f81b65aa7d1638becbe9d413f4d` | +3396 | n1/p22/m26/t1750 | n1/p20/m24/t1730 |
| `scenes/packed/models/b04-plaster.glb` | 150,352 | `ecac84e3d22c65b6fdd31086187a290f44f42608090ed5bce888b1e662943b19` | 146,956 | `8f497f8173c0b99a72ea7cf3520b18f501fef350923feaa22edb3430dee4c2c8` | +3396 | n1/p22/m26/t1856 | n1/p20/m24/t1836 |
| `scenes/packed/models/b05-stone.glb` | 87,368 | `f7a51d23dbd63753243ee10a5068e784654bed9b31e93d7132b82e29059ca199` | 84,152 | `b3b61ccb4cc8937a561bf82772424e7dab99a79023fa439433308b62abae2841` | +3216 | n1/p16/m25/t1024 | n1/p14/m23/t1004 |
| `scenes/packed/models/b06-brick-far.glb` | 170,768 | `67821c77ef6dc0ab1bc130daf4e462cf05ab69436fcfb126c12ef96120c04f02` | 167,332 | `0e415d79325e909cd57fee02d45feb8beb69c22f5de6db156cef733c5c922591` | +3436 | n1/p22/m26/t2150 | n1/p20/m24/t2130 |
| `scenes/packed/models/b07-plaster-far.glb` | 143,940 | `f6974012c517424162767239f8057fff09723713544d1bba5803f4bb3854bf4f` | 140,544 | `1c5a4660bf812db579438840b0780bc9d32996e26c809464fda2b123e3e20b14` | +3396 | n1/p22/m26/t1762 | n1/p20/m24/t1742 |
| `scenes/packed/models/b08-stone-far.glb` | 119,200 | `24de3a1d0e0511f1112a3d3e6455ae8e99da669f45448b69883bd34de501d7da` | 115,928 | `07b24c57780798ee868dc9c27b8533f77857ac174e40a89b5db3bdc5fe679578` | +3272 | n1/p22/m26/t1412 | n1/p20/m24/t1392 |
| `scenes/packed/models/b09-brick-far.glb` | 86,872 | `29c0ebf9c17a06b191a0c0ac637d9bf2c9f6706268f6f80b7a776012fa6a7f79` | 83,444 | `c2623accb4887f5ef142b02f64a56ef0212d23a43f802f94c2cb288635d0f79c` | +3428 | n1/p15/m25/t1024 | n1/p13/m23/t1004 |
| `scenes/packed/models/b09-brick.glb` | 88,240 | `569277083d490e384d2b60452e62d5a7236f1fc8b7d9b8666ed3ce5564a243da` | 84,812 | `3bea5d46dcb5975faf1f292b4f31077c6415f497428b9461ab5c6e08b8990f34` | +3428 | n1/p16/m25/t1034 | n1/p14/m23/t1014 |
| `scenes/packed/models/b10-plaster-far.glb` | 130,744 | `11131a77c7c5375bfe64d5e81ee5bcfe22a48437d4e6477e5508047b14dfdbec` | 127,320 | `df447bf3e692380c04075d47babd4ad01a0c7a69a82f1968ca1ce02396ebe50b` | +3424 | n1/p21/m26/t1586 | n1/p19/m24/t1566 |
| `scenes/packed/models/b11-stone.glb` | 95,380 | `4fb97fb6aef0f5214d46b51195d1b544647a8b99812d2fffa73b1ee8dbf89efe` | 92,160 | `3d0d69e4557797292889a9687f092cc4134227834107e8b3411547a7f3739eaf` | +3220 | n1/p20/m26/t1096 | n1/p18/m24/t1076 |
| `scenes/packed/models/b12-corner-brick.glb` | 35,232 | `c076ed2c54b5977885e758b9733f4536477484f8f3514aae7ba8ce88542279be` | 31,804 | `f18908bc28fef5b33818bf860e0c4230e03e51592ffd33a1ae10e0b7d041a157` | +3428 | n1/p14/m25/t296 | n1/p12/m23/t276 |

## موديلات المدينة (scenes/city) — 2 ملف

| المسار | الحيّ بايت | sha256 الحيّ | الريبو بايت | sha256 الريبو | الفرق | محتوى الحيّ | محتوى الريبو |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `scenes/city/pavement-20.glb` | 1,776 | `0481b789cd19f5ce91c3dde2b658c29a10c498000c050f280b15e9b3913341ee` | 1,856 | `cb790385424010b8e2140bc4f5c3b292503e87daa26120d2f16d1d8fbef4d0af` | -80 | n1/p1/m1/t6 | n1/p1/m1/t12 |
| `scenes/city/road-20.glb` | 1,472 | `44eb4305ce97a19156fb2e083eb57a31ec31b73e64b332a46c51975d338e769c` | 1,172 | `d07883ede0513d2b47970061daa4e4ec779708ff6f318b8d701cc470fe184c24` | +300 | n1/p1/m1/t2 | n1/p1/m1/t2 |

## تكتشرات الحزم (scenes/packed/textures) — 6 ملف

| المسار | الحيّ بايت | sha256 الحيّ | الريبو بايت | sha256 الريبو | الفرق | محتوى الحيّ | محتوى الريبو |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `scenes/packed/textures/concrete_wall_008_concrete_wall_008_ao_4k.jpg` | 50,862 | `bf00f02de7b9f850dec56a2dccac8a6f9dbebd66ccc7761b0ac5351e5860d994` | 187,293 | `a1a92fc454a2e7de4c6eec49a4d6c14334c37bbcd6415b07d81e0cd818694399` | -136431 | 512x512 | 512x512 |
| `scenes/packed/textures/concrete_wall_008_concrete_wall_008_diff_4k.jpg` | 25,844 | `19ffd1bcc88345f549410bd439fee09702fd54105b62ea6b86ccad48b84fdefd` | 264,288 | `d8107af568e32c6f80c050d356998f50bf0cef65b68b66eb03ed477a2ad3c47f` | -238444 | 512x512 | 512x512 |
| `scenes/packed/textures/painted_plaster_wall_painted_plaster_wall_ao_4k.jpg` | 24,956 | `686ea20e90b23c54488887e18647384e5324ddb0cea2d7beea120bac1a14a459` | 180,299 | `f2414f7d4fc15dbeb2a243537619f79898d07dd1e13169a6ea3c01714d7af34d` | -155343 | 512x512 | 512x512 |
| `scenes/packed/textures/painted_plaster_wall_painted_plaster_wall_diff_4k.jpg` | 23,926 | `25df60a6282b23527e2151fa98dd9593157e5a00cdbf7c07c469925857b2f5bf` | 344,313 | `3c412d2f4291dcdb4e96203d3621fc1638ab94cb2de496a925504fbb914c49d8` | -320387 | 512x512 | 512x512 |
| `scenes/packed/textures/red_brick_red_brick_ao_4k.jpg` | 59,780 | `0309a5d96d514cbdf4e944cbafec86f7165017a344a5153b4f137b518a1b4d51` | 257,266 | `7837a171846c3fdcdf197f9398fb33fd9cbf214187b905cea1ebe35b83c558e9` | -197486 | 512x512 | 512x512 |
| `scenes/packed/textures/red_brick_red_brick_diff_4k.jpg` | 44,776 | `b4d1fb168219c6c15bd1e3e81cc3f696f8937402d81c063fcd0cfe5effb8264f` | 418,290 | `4e04cadfa38c895aca75d2f1faaaccab1eb7a312d826d4dd2a8baef29ee76a67` | -373514 | 512x512 | 512x512 |

## تكتشرات الشارع (scenes/street/tex) — 28 ملف

| المسار | الحيّ بايت | sha256 الحيّ | الريبو بايت | sha256 الريبو | الفرق | محتوى الحيّ | محتوى الريبو |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `scenes/street/tex/contact-shadow.png` | 9,436 | `3a2c20ef760e3588d64643a261673181dbe1130b5dd18fdd8d21137641112362` | 10,996 | `6125749339c2f99eabaccba3dac27d68269ce955ed9d7c626575e10b06563fea` | -1560 | 256x256 | 256x256 |
| `scenes/street/tex/pavement.png` | 816,317 | `af028b5617887abd3ed714d6bdea205e1edeaf15d927a43d2820e3e660eafcb7` | 989,498 | `54d5313a4532d329b8ad70a8bdbb3f07a65bffea9db338e2827a71c2e1f8c79c` | -173181 | 1024x1024 | 1024x1024 |
| `scenes/street/tex/poster-00.png` | 222,927 | `c50a6d4d69de101cf8bd5d58a5fbc54a5655419947e7c2817dc5b6f5073a33e2` | 239,140 | `34a5d41cfde825d5e6c4f573db521b805d865727ffdced2542a71140fef162e1` | -16213 | 384x512 | 384x512 |
| `scenes/street/tex/poster-01.png` | 220,023 | `776165f9c778cd0ff1d66a8345ac79bf8de8f11f4e6a6023a1d7d31051d4e861` | 236,138 | `c97e49a6ba5b489046bc621ac90a28a583c0fbc21641b532d164dd3608f12d4e` | -16115 | 384x512 | 384x512 |
| `scenes/street/tex/sign-00-lit.png` | 232,582 | `2ee334f29ad8225a1acba6ad1f9366e3048efba48b4e9214796ed845ef2ea8c2` | 243,494 | `3b2ccaffbc3e3ca37efc9434c99299b2d8360aaa6a24b421d1870032e9058865` | -10912 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-00.png` | 231,596 | `501eb6abc3ef85a460ae0bfcc29f8b449e7531df172507c8a845118c7acbea8c` | 244,964 | `7e224ddad118e38acc808656da3615a73010e12241a4c709520f973c0ed9bb0f` | -13368 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-01-lit.png` | 223,068 | `1ee33041f09dc1cb3fe035df421d98440bd29fa29f97a154455ead7996d121e5` | 234,885 | `d36f784dd3e88638dbc8966696e18b64fb0f5f0ed61a8b7bdac00ad43fcff1e6` | -11817 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-01.png` | 226,944 | `85302a788b4d5a1cc201771d8f6e0fae194a96d25f69f6760520f0fc67841472` | 242,025 | `4ba49a0a9d093f8c6b221d1f24ce5f510eaad93ba979209a2dac182d642f9a16` | -15081 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-02-lit.png` | 240,035 | `7c37628e44f07c8011d064d1dfd334503e491fbe2d6db7939cf494439eec95a2` | 248,499 | `c72425f51a471af533455a0379341a74519deed9ebe58e1d8bdba83c38a958b3` | -8464 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-02.png` | 246,225 | `9b6c654099ca7afb28b4eece8c66cf522908b015c4d8ee71c030c59c4707a721` | 256,906 | `554c3bd7f43014d3d482ff4609bc5f4e63fd135f10d1e36786050507e8a42588` | -10681 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-03-lit.png` | 231,296 | `ff1e7f74f84bb65a2ac23d55f37841aa5691bcaa0dbd3797db02b92e6ada4121` | 243,318 | `2a0e682da4785d7bf5b4808176b73d6bdcb3d13fd6c18ec67914124837aedd09` | -12022 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-03.png` | 249,504 | `9a21c2239b4c4d8ec6eda00375b546c0d6ef52c6e837272a3d0a1b27b18f8fde` | 262,053 | `59f7be134ead512655c0f9dd1c9599560517de834bdf41b2aaccb816b5bfcace` | -12549 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-04-lit.png` | 232,027 | `5899f22b6eb780b74757743bc218e5b25849094eb5f4c3e933f8623a145fce97` | 242,515 | `e5058c40faf7214a32dd0ec5790654a9c6320cb501d509a7f779f7e6f26e96a9` | -10488 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-04.png` | 260,055 | `ecb1079aeab49c54fff2c85fb423bd0d785a190ebf6e04acda2b2e201963e6ec` | 267,819 | `840fa8d1cf85bdbb83f4a6b642b8f4069f974c99a87a316e84e1b1acd7fba75c` | -7764 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-05-lit.png` | 228,248 | `d236d219b57dce4e3adb47073280f38e9731955908a970db5705728869e3db23` | 239,588 | `36b89f14b92200047d4463f0e4a61c1b1076ca72885ef8bfee9eb09bed072b8b` | -11340 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-05.png` | 229,995 | `6ae18dfa13b3fb26051517f54500de5153a545d1f650872d10e1a07904ed324a` | 242,735 | `26168ef4f7bd67a6781dfc25fff135844ca8f7c3e8b3b865186b1e67d1e66e20` | -12740 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-06-lit.png` | 234,958 | `3bdd13ad2d93ce79a17cde0f5684afc99acef1c02bc85657a02e0a0dae8d16df` | 244,996 | `c7bf77d1ecde1a4314d935a43177eb89008fdf83ccb16a3993c9b26c850c3f6d` | -10038 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-06.png` | 227,375 | `158cb22d1e91a340c502af96424ad3ab56296f144e09680d34097eef2c2fa403` | 240,955 | `4e774933d0704b9b9bb6b549bc2ee33f867e5849db4520e134540a7e2f084cfd` | -13580 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-07-lit.png` | 225,695 | `79d74d2e9ea0d8c6224aff473ec76e9101fbe0b06c0d3f8306e1cc5c8a92d272` | 236,830 | `c94efa283bc1ceceaed153de741352354a2d2bf7ae939dcc70ba188cadfaf6a8` | -11135 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-07.png` | 239,711 | `96b07f509fc4d487591f2ba13bd7b848a70d4a9a73894c771e94a2e40970626f` | 251,751 | `d9f5afd4c818c9b1aea2604d71c8950ff7692e3e819b64805722c4e4260faf2c` | -12040 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-08-lit.png` | 240,603 | `6d44af93929733b60cc6bc4a90fe9f3a8d9883c65fc329f5463d534d7c562457` | 248,594 | `c779553fc9ef6f86ff157d2332942159682f39766e6a46cd8c8d49a1ab0977cb` | -7991 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-08.png` | 241,936 | `8b206e106019f0240dd8f07514817858eb7880eaa81e793cf7ebaf59dde2bf13` | 251,910 | `9a16d64c05f7e8a2ef0fe45d68d47cb91e1ca95035d188b54e877922e27f0f1c` | -9974 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-09-lit.png` | 231,817 | `059ec56e2ceb3af0f26201cce6c7c87e55108a148dc6813f16b01a64edaa245f` | 241,843 | `c49b6b5f78a3ccfd1685b1e79dcd87bdb3c761d7421ef9c9e0a61ac8e66be872` | -10026 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-09.png` | 220,166 | `c9e4d754547cd1eb74903bc400cc83f7715c359a4aa0817ced001d684da9b931` | 235,068 | `63e08979bd012403c311518ace66f98c044c739bb88421659cd62ced3051a2b5` | -14902 | 1024x192 | 1024x192 |
| `scenes/street/tex/sign-blade-back.png` | 230,473 | `b808057129ab3dd6eee67664726a7e97e8f0594a064543437ebb6d45de332860` | 239,609 | `356d2b1009d7788ceef922e3e68d75399f3641db03a553bfad9f2911d07bebec` | -9136 | 384x512 | 384x512 |
| `scenes/street/tex/sign-blade.png` | 230,473 | `b808057129ab3dd6eee67664726a7e97e8f0594a064543437ebb6d45de332860` | 239,609 | `356d2b1009d7788ceef922e3e68d75399f3641db03a553bfad9f2911d07bebec` | -9136 | 384x512 | 384x512 |
| `scenes/street/tex/soft-rect.png` | 3,515 | `53dd36eb90f9b968d2b74894aadef6366f7b53b592fef989ab0f9e0b00eb1807` | 4,017 | `c6daa7e3fe08c3dcb39cb9297b8d1db6f8848398560ba7f6e784616c025d07be` | -502 | 256x256 | 256x256 |
| `scenes/street/tex/street-plate.png` | 83,562 | `8e67eeaa67070ee5c6fdce59a0c3f777d3709b446b55fbd6a59cf2c96c6dfa6b` | 85,948 | `ee5bc3618eaeb4b9a4322350261d1ffbb267758872e99492e0e0faac301d9575` | -2386 | 512x128 | 512x128 |

## ملفات مفردة — 2 ملف

| المسار | الحيّ بايت | sha256 الحيّ | الريبو بايت | sha256 الريبو | الفرق | محتوى الحيّ | محتوى الريبو |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `scenes/floor-grid.png` | 577 | `327777a30b51cbfd448157ebeddb59d7e9419de55517efbe1c83d5665b5fe82f` | 585 | `46a8f4b24eea98cb35e62805c0a3d9b7260f48e8b30b4402d2993b93c0877e8c` | -8 | 256x256 | 256x256 |
| `scenes/street-kit.nawah` | 1,733 | `210d4a6078427d1a04a4f58b25508dafbeac178d1947ca32d363af95d4f29d1c` | 1,659 | `c1468b685a033cbf32fc23f205790c147b91b955191c01deda96627db2906505` | +74 | 42 lines | 40 lines |

# مقارنة المحتوى للـ55 — هندسة الموديلات وبكسل التكتشرات

قياس فقط على نسخ محلية. مفيش قرار نسخة مرجعية، ومفيش لمسة إنتاج.

## ١) الموديلات الـ19

| الملف | رؤوس الحيّ | رؤوس الريبو | مضافة | ناقصة | متحركة | صندوق الرؤوس المضافة (min x,y,z → max x,y,z) |
| --- | --- | --- | --- | --- | --- | --- |
| `pavement-20.glb` | 8 | 8 | +0 | +0 | 0 | — |
| `road-20.glb` | 4 | 4 | +0 | +0 | 0 | — |
| `b00-brick-far.glb` | 1220 | 1204 | +16 | +0 | 0 | -4.56, -0.15, -8.06 → 4.56, 1.75, 0.06 |
| `b01-plaster-far.glb` | 546 | 530 | +16 | +0 | 0 | -2.76, -0.15, -8.06 → 2.76, 1.75, 0.06 |
| `b01-plaster.glb` | 534 | 518 | +16 | +0 | 0 | -2.76, -0.15, -8.06 → 2.76, 1.75, 0.06 |
| `b02-stone.glb` | 1484 | 1468 | +16 | +0 | 0 | -5.01, -0.15, -8.06 → 5.01, 1.75, 0.06 |
| `b03-brick-far.glb` | 910 | 894 | +16 | +0 | 0 | -3.06, -0.15, -8.06 → 3.06, 1.75, 0.06 |
| `b03-brick.glb` | 916 | 900 | +16 | +0 | 0 | -3.06, -0.15, -8.06 → 3.06, 1.75, 0.06 |
| `b04-plaster-far.glb` | 1199 | 1183 | +16 | +0 | 0 | -5.46, -0.15, -8.06 → 5.46, 1.75, 0.06 |
| `b04-plaster.glb` | 1257 | 1241 | +16 | +0 | 0 | -5.46, -0.15, -8.06 → 5.46, 1.75, 0.06 |
| `b05-stone.glb` | 695 | 679 | +16 | +0 | 0 | -3.36, -0.15, -8.06 → 3.36, 1.75, 0.06 |
| `b06-brick-far.glb` | 1460 | 1444 | +16 | +0 | 0 | -4.56, -0.15, -8.06 → 4.56, 1.75, 0.06 |
| `b07-plaster-far.glb` | 1206 | 1190 | +16 | +0 | 0 | -4.11, -0.15, -8.06 → 4.11, 1.75, 0.06 |
| `b08-stone-far.glb` | 976 | 960 | +16 | +0 | 0 | -5.01, -0.15, -8.06 → 5.01, 1.75, 0.06 |
| `b09-brick-far.glb` | 695 | 679 | +16 | +0 | 0 | -3.06, -0.15, -8.06 → 3.06, 1.75, 0.06 |
| `b09-brick.glb` | 699 | 683 | +16 | +0 | 0 | -3.06, -0.15, -8.06 → 3.06, 1.75, 0.06 |
| `b10-plaster-far.glb` | 1081 | 1065 | +16 | +0 | 0 | -2.76, -0.15, -8.06 → 2.76, 1.75, 0.06 |
| `b11-stone.glb` | 751 | 735 | +16 | +0 | 0 | -3.36, -0.15, -8.06 → 3.36, 1.75, 0.06 |
| `b12-corner-brick.glb` | 214 | 198 | +16 | +0 | 0 | -3.63, -0.15, -8.06 → 3.63, 1.75, 0.06 |

## ٢) التكتشرات الـ35 — فرق البكسل

| الملف | PSNR (dB) | متوسط الفرق | أقصى فرق | بايت الحيّ | بايت الريبو |
| --- | --- | --- | --- | --- | --- |
| `scenes/packed/textures/red_brick_red_brick_diff_4k.jpg` | 33.90 | 3.79 | 51 | 44,776 | 418,290 |
| `scenes/packed/textures/concrete_wall_008_concrete_wall_008_ao_4k.jpg` | 35.56 | 3.07 | 30 | 50,862 | 187,293 |
| `scenes/packed/textures/red_brick_red_brick_ao_4k.jpg` | 35.62 | 3.16 | 32 | 59,780 | 257,266 |
| `scenes/packed/textures/painted_plaster_wall_painted_plaster_wall_diff_4k.jpg` | 39.29 | 2.12 | 32 | 23,926 | 344,313 |
| `scenes/packed/textures/concrete_wall_008_concrete_wall_008_diff_4k.jpg` | 39.39 | 2.03 | 30 | 25,844 | 264,288 |
| `scenes/packed/textures/painted_plaster_wall_painted_plaster_wall_ao_4k.jpg` | 39.99 | 1.93 | 24 | 24,956 | 180,299 |
| `scenes/floor-grid.png` | 99.00 | 0.0 | 0 | 577 | 585 |
| `scenes/street/tex/contact-shadow.png` | 99.00 | 0.0 | 0 | 9,436 | 10,996 |
| `scenes/street/tex/pavement.png` | 99.00 | 0.0 | 0 | 816,317 | 989,498 |
| `scenes/street/tex/poster-00.png` | 99.00 | 0.0 | 0 | 222,927 | 239,140 |
| `scenes/street/tex/poster-01.png` | 99.00 | 0.0 | 0 | 220,023 | 236,138 |
| `scenes/street/tex/sign-00-lit.png` | 99.00 | 0.0 | 0 | 232,582 | 243,494 |
| `scenes/street/tex/sign-00.png` | 99.00 | 0.0 | 0 | 231,596 | 244,964 |
| `scenes/street/tex/sign-01-lit.png` | 99.00 | 0.0 | 0 | 223,068 | 234,885 |
| `scenes/street/tex/sign-01.png` | 99.00 | 0.0 | 0 | 226,944 | 242,025 |
| `scenes/street/tex/sign-02-lit.png` | 99.00 | 0.0 | 0 | 240,035 | 248,499 |
| `scenes/street/tex/sign-02.png` | 99.00 | 0.0 | 0 | 246,225 | 256,906 |
| `scenes/street/tex/sign-03-lit.png` | 99.00 | 0.0 | 0 | 231,296 | 243,318 |
| `scenes/street/tex/sign-03.png` | 99.00 | 0.0 | 0 | 249,504 | 262,053 |
| `scenes/street/tex/sign-04-lit.png` | 99.00 | 0.0 | 0 | 232,027 | 242,515 |
| `scenes/street/tex/sign-04.png` | 99.00 | 0.0 | 0 | 260,055 | 267,819 |
| `scenes/street/tex/sign-05-lit.png` | 99.00 | 0.0 | 0 | 228,248 | 239,588 |
| `scenes/street/tex/sign-05.png` | 99.00 | 0.0 | 0 | 229,995 | 242,735 |
| `scenes/street/tex/sign-06-lit.png` | 99.00 | 0.0 | 0 | 234,958 | 244,996 |
| `scenes/street/tex/sign-06.png` | 99.00 | 0.0 | 0 | 227,375 | 240,955 |
| `scenes/street/tex/sign-07-lit.png` | 99.00 | 0.0 | 0 | 225,695 | 236,830 |
| `scenes/street/tex/sign-07.png` | 99.00 | 0.0 | 0 | 239,711 | 251,751 |
| `scenes/street/tex/sign-08-lit.png` | 99.00 | 0.0 | 0 | 240,603 | 248,594 |
| `scenes/street/tex/sign-08.png` | 99.00 | 0.0 | 0 | 241,936 | 251,910 |
| `scenes/street/tex/sign-09-lit.png` | 99.00 | 0.0 | 0 | 231,817 | 241,843 |
| `scenes/street/tex/sign-09.png` | 99.00 | 0.0 | 0 | 220,166 | 235,068 |
| `scenes/street/tex/sign-blade-back.png` | 99.00 | 0.0 | 0 | 230,473 | 239,609 |
| `scenes/street/tex/sign-blade.png` | 99.00 | 0.0 | 0 | 230,473 | 239,609 |
| `scenes/street/tex/soft-rect.png` | 99.00 | 0.0 | 0 | 3,515 | 4,017 |
| `scenes/street/tex/street-plate.png` | 99.00 | 0.0 | 0 | 83,562 | 85,948 |
