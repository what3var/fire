const T0 = process.hrtime.bigint();
const n = @N@, rounds = @M@;
let total = 0;
for (let r = 0; r < rounds; r++) {
  const l = [];
  for (let i = 0; i < n; i++) l.push(i);
  for (const v of l) total += v;
}
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(total)); console.log("kernel_us=" + us);
