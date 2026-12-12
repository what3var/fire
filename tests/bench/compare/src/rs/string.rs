use std::hint::black_box; use std::time::Instant;
fn main() {
    let t = Instant::now();
    let n: i64 = black_box(@N@); let m: i64 = @M@;
    let s: String = black_box(String::from("Hello, World, again")); let mut total: i64 = 0;
    for _ in 0..n {
        let sub: String = s[3..7].to_string();
        total = total + s.find('o').map(|v| v as i64).unwrap_or(-1) + black_box(sub).len() as i64 + s.len() as i64;
    }
    let mut text = String::new();
    for _ in 0..m { text = format!("{}ab", text); }
    total += text.len() as i64;
    let us = t.elapsed().as_micros();
    println!("{}\nkernel_us={}", total, us);
}
