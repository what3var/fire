use std::hint::black_box; use std::time::Instant;
struct Counter { count: i64, step: i64 }
impl Counter {
    #[inline(never)] fn inc(&mut self) { self.count = self.count + self.step; }
    #[inline(never)] fn get(&self) -> i64 { self.count }
}
fn main() {
    let t = Instant::now();
    let n: i64 = black_box(@N@); let mut c = Counter { count: 0, step: 2 };
    for _ in 0..n { c.inc(); }
    let r = c.get();
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", r, us);
}
