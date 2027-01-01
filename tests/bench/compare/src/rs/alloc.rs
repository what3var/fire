use std::hint::black_box; use std::time::Instant;
struct Point { x: i64, y: i64 }
fn main() {
    let t = Instant::now();
    let n: i64 = black_box(@N@); let mut s: i64 = 0;
    for i in 0..n { let p = black_box(Box::new(Point { x: i, y: i + 1 })); s = s + p.x + p.y; }
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", s, us);
}
