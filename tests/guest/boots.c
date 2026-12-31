// A synthetic image for --boots (runtime/guest/main.cpp boots_patch, runtime/hle/boots.cpp), nothing
// ROM-derived: the words boots_patch checks at the USA row's item call, a player, its buttons and a
// save block, and a use of an item that only notes what it was given. It presses the d-pad and looks:
//   - left uses the Iron Boots (69) and right the Hover Boots (70), with the play state and the player,
//     and the game then gets "no item" for the press
//   - an item button newly pressed, or no d-pad press, goes the game's own way
//   - none while a bit of the player's state bars it, for a child, or without the boots
// The up/down mapping also tests the independent trigger shortcuts from boots.input.
#include "hid_test.h"
#include "vblank_test.h"

typedef uint32_t u32;

u32 button(u32 index);   // the routine from its item call on; the answer is the item the game goes on with
__asm__(
    ".section .pollsite, \"awx\"\n"   // poll_patch's word, or the USA row is refused
    "  .word 0x8AFFFEBB\n"
    ".section .itemcall, \"awx\"\n"   // 0x0034D1EC: the call at +8, the use's at +0xE8
    "itemcall:\n"
    "  mov r1, r4\n"
    "  mov r0, r11\n"
    "  bl item_of\n"
    "  cmp r0, #254\n"
    "  pop {r4, r5, r6, r7, r8, r9, r10, r11, pc}\n"
    "  .org 0xe0\n"
    "  mov r1, r6\n"
    "  mov r0, r11\n"
    "  bl use_item\n"
    "  bkpt #0\n"
    ".text\n"
    ".globl button\n"
    "button:\n"
    "  push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n"
    "  mov r4, r0\n"
    "  ldr r6, =player\n"
    "  ldr r11, =play\n"
    "  ldr r12, =itemcall\n"
    "  bx r12\n"
    ".ltorg\n");

unsigned char save[0x100] __attribute__((section(".saveblock"), used, aligned(4)));
u32 player[0x3000 / 4], play[4], keys[2];   // keys: held, newly pressed
u32 asked, used, use_play, use_player;

u32 item_of(u32 p, u32 index) {
  asked = p == (u32)play ? index : 99;
  return index == 6 ? 255 : 10 + index;
}
void use_item(u32 p, u32 who, u32 item) { use_play = p, use_player = who, used = item; }

// The item used for `pressed`, 0 none, with the game's own answer checked.
static u32 press(u32 pressed, u32 index) {
  keys[1] = pressed;
  asked = 77, used = 0, use_play = 0, use_player = 0;
  const u32 item = button(index);
  CHECK(item == (index == 6 ? 255 : 10 + index));
  CHECK(used == 0 ? asked == index : asked == 77 && use_play == (u32)play && use_player == (u32)player);
  return used;
}

enum { RIGHT = 1 << 4, LEFT = 1 << 5, UP = 1 << 6, DOWN = 1 << 7, A = 1 };

// One action per press, including when updates skip a HID sample.
// Only the accompanying A press can appear in the game's button history.
static void shortcuts(void) {
  vb_setup(1);
  vb_done = gsp_new_event();
  CHECK(vb_start_reader() == 0);
  CHECK(hid_ipc_handles(hid_session()) == 0);
  CHECK(hid_map(t_cmd()[3], 1) == 0);
  const volatile u32* hid = (const volatile u32*)0x10002000u;
  static const u32 items[] = {69, 0, 0, 0, 70, 0, 69, 0, 0, 0, 0};
  for (u32 i = 0; i < sizeof items / sizeof items[0]; ++i) {
    CHECK(vb_wait(vb_done) == 0);
    const u32 index = i & 7;
    const volatile u32* entry = hid + (0x28 + 0x10 * index) / 4;
    CHECK(hid[0x10 / 4] == index);
    CHECK(hid[0x1C / 4] == (i == 0 ? A : 0));
    CHECK(entry[0] == hid[0x1C / 4] && entry[1] == (i == 0 ? A : 0) && entry[2] == (i == 1 ? A : 0));
    // Take the first Hover on the next tick. Ignore both ticks of the
    // second Hover so a missed action cannot fire on returning to play.
    if (i == 3 || i == 8 || i == 9) continue;
    CHECK(press(entry[1], 6) == items[i]);
    CHECK(press(0, 6) == 0);
  }
}

void test_main(void) {
  player[0x29C8 / 4] = (u32)keys;
  save[0x8C + 24] = 69, save[0x8C + 25] = 70;
  const u32 left = press(LEFT, 6), right = press(RIGHT, 6);
  const u32 up = press(UP, 6), down = press(DOWN, 6);
  if (up || down) {
    CHECK(!left && !right && up == 69 && down == 70);
    shortcuts();
  }
  t_print(up ? "boots: iron up, hover down"
          : left == 69 && right == 70 ? "boots: iron left, hover right"
          : left == 70 && right == 0 ? "boots: hover left, right off"
          : left == 0 && right == 0  ? "boots: none" : "boots: WRONG");
  CHECK(press(0, 6) == 0 && press(UP | A, 6) == up);
  CHECK(press(LEFT | A, 6) == left);
  for (u32 i = 0; i < 6; ++i) CHECK(press(LEFT, i) == 0);
  static const u32 bar1[] = {1u << 13, 1u << 21, 1u << 23};
  for (u32 i = 0; i < 3; ++i) {
    player[0x1710 / 4] = bar1[i];
    CHECK(press(LEFT, 6) == 0);
  }
  player[0x1710 / 4] = ~0x00A02000u;
  CHECK(press(LEFT, 6) == left);
  player[0x1710 / 4] = 0;
  player[0x1714 / 4] = 1u << 18;
  CHECK(press(LEFT, 6) == 0);
  player[0x1714 / 4] = 0;
  save[4] = 1;                                     // a child
  CHECK(press(LEFT, 6) == 0 && press(RIGHT, 6) == 0);
  save[4] = 0;
  save[0x8C + 24] = save[0x8C + 25] = 0xFF;        // not found yet
  CHECK(press(LEFT, 6) == 0 && press(RIGHT, 6) == 0);
  PASS("boots");
}
