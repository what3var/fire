const T0 = process.hrtime.bigint();
const n = @N@, passes = @M@;
const a = new Float64Array(n);   // doubles hold the int values exactly (< 2^53); a plain Array of smis is similar
let total = 0;
for (let p = 0; p < passes; p++) {
  for (let i = 0; i < n; i++) a[i] = i + p;
  for (let i = 0; i < n; i++) total += a[i];
}
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(total)); console.log("kernel_us=" + us);
