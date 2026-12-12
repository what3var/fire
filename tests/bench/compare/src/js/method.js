class Counter {
  constructor() { this.count = 0; this.step = 2; }
  inc() { this.count = this.count + this.step; }
  get() { return this.count; }
}
const T0 = process.hrtime.bigint();
const n = @N@;
const c = new Counter();
for (let i = 0; i < n; i++) c.inc();
const r = c.get();
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(r)); console.log("kernel_us=" + us);
