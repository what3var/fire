use std::hint::black_box; use std::time::Instant;
fn main() {
    let t = Instant::now();
    let n: i64 = black_box(@N@); let mut x: f64 = 0.0;
    for i in 0..n { x = x + (i as f64) * 0.5 - x / 3.0; }
    let r = (x * 1000.0) as i64;
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", r, us);
}
