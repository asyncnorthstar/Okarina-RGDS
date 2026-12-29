#pragma once

#include <stdint.h>

#include <algorithm>
#include <iterator>

#include "hud-atlas.h"
#include "hud-map.h"
#include "texture.h"

namespace hud_art {

// FNV-1a of the encoded 128x128 textures from the US Rev 1 RomFS.
// /menu/map/fm contains 24 field maps. The ten *_i directories contain
// 239 dungeon room maps. Omit duplicates and one fully transparent room.
// The large maps in fm_l and the floor plans use separate textures.
using hud_map::FieldStyle;
struct FieldSheet {
  uint64_t hash;
  FieldStyle style;
};
inline constexpr FieldSheet field_maps[] = {
    {0x120b6ea57cd1f2ce, FieldStyle::Lake},        // 06_1
    {0x23979f1cd2f7c23b, FieldStyle::Mixed},       // 03
    {0x29a1ddc058f1fc55, FieldStyle::Paths},       // 15_1
    {0x2de0b41285a629a8, FieldStyle::Dark},        // 12_1
    {0x32aac2cbeae44ea0, FieldStyle::Dark},        // 09_1
    {0x43cb209007ecc370, FieldStyle::DrainedLake}, // 06_2
    {0x50629b257e82dec3, FieldStyle::Dark},        // 09_2
    {0x50e2b993e7f989a3, FieldStyle::Dark},        // 11
    {0x5966ed4d1ddfeb36, FieldStyle::Dark},        // 12_2
    {0x5d8f821352bdd23c, FieldStyle::Dark},        // 02_2
    {0x5f134715633c959b, FieldStyle::Dark},        // 02_1
    {0x692632ced5b3a8c5, FieldStyle::Dark},        // 07
    {0x882ac34d75920cd7, FieldStyle::Standard},    // 10 and 13
    {0xa9776efd1b474deb, FieldStyle::Kokiri},      // 04
    {0xabe67739a9727ed8, FieldStyle::Maze},        // 05
    {0xac997991a5162976, FieldStyle::Mixed},       // 15_2
    {0xc915059bc1a6889d, FieldStyle::Standard},    // 00
    {0xcb0f88683e902ffd, FieldStyle::Area18},      // 18
    {0xdc2ec7bf349d3bd7, FieldStyle::Area17},      // 17
    {0xdf9f3c4263adb16a, FieldStyle::Dark},        // 16
    {0xf0ab786e9bfd493b, FieldStyle::Dark},        // 01
    {0xf4ca8ae46734d299, FieldStyle::Dark},        // 08
    {0xf62444dfc319120a, FieldStyle::Dark},        // 20
};

inline constexpr uint64_t dungeon_etc[] = {
    0x0897063830e9cb23, 0x150ed9bc151ee73a, 0x236fa63ed46cc9c6, 0x286763bba168755c,
    0x48b6c90aa7b8b855, 0x566b78845ca4ac2e, 0x5781f1b7c9d54f0a, 0x57d15079004558a0,
    0x5b2e776e5fdbcdf9, 0x5f1131a40496a0d7, 0x656b57ddc626a9cd, 0x6e099b885c23d44e,
    0x70d85bd98d50922a, 0x7221e2a0b6af2654, 0x789f4bce7772848f, 0x7afa5dca64ac34e8,
    0x7ea7de5374225ee7, 0x7f6799c7815771cb, 0x801c4e04c3333dec, 0x8cc4c928d990f772,
    0xb0e3616a36ef0304, 0xb6b665756c82503f, 0xb712d846d16381d5, 0xba9bb2a4f4c045c3,
    0xcee96ee613cad668, 0xcfad2c61e6edaf0d, 0xd40993340b02bd50, 0xd56230174681aca5,
    0xd6642055294b1ad0, 0xe80e542aa9bd1e64, 0xea395284cad0aec7, 0xf6f4d19ead7f2ed8,
    0xfae7853fd9d131b7,
};

inline constexpr uint64_t dungeon_rgba[] = {
    0x006808e55b3c90a2, 0x008f1db4928d8101, 0x0374aa07750be30c, 0x038e2245c513649f,
    0x03fb6205a6e09ef4, 0x04629f28a36fc703, 0x0710ddbfe79fb90d, 0x0ac5b75dacf895a5,
    0x0b9b79cb92e06733, 0x0ce3c33b69c97cdd, 0x0e81a515fc1dfd69, 0x123e6b82682f2521,
    0x12cba8c991d70fdd, 0x17a1f99ed5691cd5, 0x17ab9fb990b6a247, 0x1912dbcdd2d40bc6,
    0x199c5b671250278e, 0x199e0d7d8a06e9b1, 0x1bb975ea66678d31, 0x1c943d82f8a2d8d9,
    0x1d26608ddd35ad39, 0x1f92b10f08f5e1a1, 0x207000f0308d5944, 0x232efa1fcd4e8a9f,
    0x23ef7ebadbe7d3be, 0x24056455888220f8, 0x246ddb086914625f, 0x27a9009e27db97c5,
    0x281a61490e85d364, 0x2a5e4ece927aaef9, 0x2bd27b5dd4b2f603, 0x2df5cbc6a4cc0cdd,
    0x2df6313c9730bf7a, 0x30934acbc18ee6f5, 0x309e77613c5a5086, 0x337cedb1e24f4b19,
    0x342c9fcc03b06eaa, 0x34bc80ec949ef90a, 0x34c63b2b2981cd41, 0x3539e83338dd412c,
    0x35a7c5797312751c, 0x36c9f6126f64458f, 0x3751129f3def6ec5, 0x3a42dd513c2fe68f,
    0x3b5ec7136e319410, 0x3cce5760d33a1699, 0x3d5ae87c47a4fffc, 0x3f8c0504aa5d2c00,
    0x409e2998e0493d01, 0x432a02b0dad454e5, 0x438f06ecebd9459c, 0x43f44f128e1e89fe,
    0x447c1ee684205166, 0x451fe3c13f265919, 0x45ecb180c84b124d, 0x461602f948528fa5,
    0x46d6841a97ddf045, 0x486558cdc37dfd77, 0x4a4cfa16d913865d, 0x4ea43199e87d3cf8,
    0x502c14fa7ba107c5, 0x51019d6ae2f037c9, 0x515e0c22fa59c2d6, 0x523652c676ed3c41,
    0x53c00f895f79a87d, 0x55a6802cf0fa567c, 0x56a6f9394f489be4, 0x5918060f1ea7a1b0,
    0x59875b759552e372, 0x636b4711f2c803cd, 0x64c7a6c7d456b199, 0x6693c3833a7f53a3,
    0x674d3f2813eecfb6, 0x67c8a4262d45da9f, 0x69b88f170fa7f402, 0x6b015dc67f0daf54,
    0x6b27ddd08a6c1710, 0x6d18359ccf4eae78, 0x738a3230d9aff11d, 0x73bf747b1d736af0,
    0x7502cd76d0fe2790, 0x77a482393f43e7d5, 0x78b3d42d4ca71634, 0x78d5e67f1de304e6,
    0x7931bf4e73f89b40, 0x79e03aa2d7b6cabc, 0x7a5e8ee9c7fdb237, 0x7f88d21a76d0fa51,
    0x7f9e6bfd2202fd4e, 0x81470df629b46995, 0x83144544c060f1f5, 0x85a36db06578c668,
    0x8605a8176440cb18, 0x864523b1fb783751, 0x864ebe45577ddb5a, 0x87da1b2e3bb1d0d9,
    0x895f9ca468c170d6, 0x89a67818e4a76ae1, 0x89e0101c4d6a3005, 0x8bcf1e81855cc6aa,
    0x8c0363cc3729563d, 0x8cfd6910fd0d5dc5, 0x8f14579c9f207d3d, 0x93fc6e7f040123fe,
    0x94327e5b5e2fa731, 0x94b95367bf59117d, 0x95f288fcc3eb8c84, 0x9afbc25446ec2766,
    0x9c6fbdf3b8d66cb7, 0x9d16e6253a871454, 0x9d63d538fe0fde64, 0x9eb12df781b3aea7,
    0x9f2b39712dfc44b5, 0xa018b8610011a1d7, 0xa14a15362f91f4b1, 0xa14bd85b5af28368,
    0xa4a5dd2dc5fd3ef5, 0xa61961cda572dbd1, 0xa7d31b70b71a1111, 0xa8c3c9b445d58f2a,
    0xa97161f92d6e2aed, 0xa98920c53ee9f626, 0xaaaaa02e39b7728d, 0xac26c3ef2eb092c1,
    0xadb603e8438d1424, 0xae1beac13a77fd85, 0xaf079603eeab7348, 0xaf19250f4b161a87,
    0xb1f45a3193788add, 0xb2619d14625b1a35, 0xb2a67e5f6def7688, 0xb4055e01c509b6ad,
    0xb4fe0c7cf9276287, 0xb69eda3b4d7f0135, 0xb8286032a015d7d5, 0xbc4fafb5cc53e526,
    0xbc5cd923b0812765, 0xbcc4e3202911ab96, 0xc119b2e9c7d8b14d, 0xc26f75c458087a6f,
    0xc2bfcf89b43e953d, 0xc2dafdd1602ec256, 0xc2f4bd3472ca070b, 0xc3c4ca94bbd46dfd,
    0xc53e7a61ca446bfc, 0xc5e39a1e3c623b1d, 0xc8401b48ea3014a9, 0xc89772bd13871d29,
    0xca308350ff38f32e, 0xcb03730b8834c8d1, 0xccecdb162418bc60, 0xcd99ae594c5286b9,
    0xcedd305a9c966d09, 0xd5132f817a168f5b, 0xd67eb4dcf555bd04, 0xd70b9965b1649eed,
    0xd80e7327a9b880a7, 0xd990ebd0b2bcfb9b, 0xdce57e3d47bdb24d, 0xde0854f6b0869a08,
    0xdf0f6efcfaeff38d, 0xdf77cdfd36bd3f11, 0xe17f75e5333620d8, 0xe3cb2ed32c277bcc,
    0xe43fb309a2bfa622, 0xe4c83e00043604d5, 0xe61469723b3cf200, 0xe80a8e37f0971ba4,
    0xea265b240a900fd1, 0xebe7fae30a5d0f7b, 0xebfb2157ad3ab5e9, 0xf0baa4a1a02791f4,
    0xf180ffbde77cf10d, 0xf1dc070358d131bf, 0xf459035d03288da3, 0xf4e5a240408a4a76,
    0xf548c8c75b379efd, 0xf64a5d50da73fc3f, 0xf75591364cc9ade9, 0xf7ae9da3732eaea1,
    0xf8d1902f7aaea99c, 0xf95d0443a888575d, 0xfa66196ee90fd52c, 0xfc04c08dc8d9b099,
    0xfcdc3ba7e6c662dd, 0xfd03b91f63ac3d7c, 0xfd4eedcea97962fe, 0xfddd449ec2cc0651,
    0xfecd3ecfebca1b89, 0xff82be7fffe925e8,
};

inline Page match_minimap(unsigned format, uint64_t hash, FieldStyle *style = nullptr) {
  auto found = [hash](const auto &maps) {
    return std::binary_search(std::begin(maps), std::end(maps), hash);
  };
  if (format == pica::kTexETC1A4) {
    const auto *sheet = std::lower_bound(std::begin(field_maps), std::end(field_maps), hash,
        [](const FieldSheet &f, uint64_t key) { return f.hash < key; });
    if (sheet != std::end(field_maps) && sheet->hash == hash) {
      if (style) *style = sheet->style;
      return FieldMap;
    }
    if (found(dungeon_etc)) return RoomMap;
  } else if (format == pica::kTexRGBA4 && found(dungeon_rgba)) {
    return RoomMap;
  }
  return None;
}

}  // namespace hud_art
