function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
const T0 = process.hrtime.bigint();
const r = fib(@N@);
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(r)); console.log("kernel_us=" + us);
