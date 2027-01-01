use std::hint::black_box; use std::time::Instant;
fn main() {
    let t = Instant::now();
    let n: i64 = black_box(@N@); let mut s: i64 = 0;
    for i in 0..n { s += i % 7; }
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", s, us);
}
