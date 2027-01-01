use std::hint::black_box; use std::time::Instant;
fn fib(n: i64) -> i64 { if n < 2 { n } else { fib(n - 1) + fib(n - 2) } }
fn main() {
    let t = Instant::now();
    let r = fib(black_box(@N@));
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", r, us);
}
