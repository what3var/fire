use std::hint::black_box; use std::time::Instant;
fn main() {
    let t = Instant::now();
    let n: i64 = black_box(@N@);
    let add: Box<dyn Fn(i64, i64) -> i64> = black_box(Box::new(|a, b| a + b));
    let mut acc: i64 = 0;
    for i in 0..n { acc = add(acc, i); }
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", acc, us);
}
