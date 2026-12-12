use std::hint::black_box; use std::time::Instant;
fn main() {
    let t = Instant::now();
    let n: usize = black_box(@N@); let passes: i64 = @M@;
    let mut a = vec![0i64; n]; let mut total: i64 = 0;
    for p in 0..passes {
        for i in 0..n { a[i] = i as i64 + p; }
        for i in 0..n { total += a[i]; }
    }
    black_box(&a);
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", total, us);
}
