use std::hint::black_box; use std::time::Instant;
fn main() {
    let t = Instant::now();
    let n: i64 = black_box(@N@); let rounds: i64 = @M@; let mut total: i64 = 0;
    for _ in 0..rounds {
        let mut l: Vec<i64> = Vec::new();
        for i in 0..n { l.push(i); }
        for v in &l { total += *v; }
        black_box(&l);
    }
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", total, us);
}
