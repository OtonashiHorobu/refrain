module sample::layouts; version 2;
enum code : i64 {
    /// Explicit upper bound.
    high = 9223372036854775807, low = 0,
}
#[tag(1.25, raw, "raw", 0xA)]
struct item { class: i32 = 7; name: string = "\r\n\t\"\\"; }
packet "sample:packet" = 0xA { items: array<item>; }
record row { key: code; count: u32 = 0; }
