// Sequential byte cursor over a Fetch ReadableStream reader. Keeps memory
// bounded: only chunks needed by the caller are buffered, and `collect`
// jumps across sparse byte ranges of a large file (data.win is ~408 MB).

export class StreamCursor {
  constructor(reader) {
    this.reader = reader;
    this.chunks = [];
    this.avail = 0;
    this.pos = 0;
    this.done = false;
  }

  async fill(need) {
    while (this.avail < need && !this.done) {
      const res = await this.reader.read();
      if (res.done) {
        this.done = true;
        break;
      }
      const chunk = res.value;
      if (!chunk || !chunk.length) continue;
      this.chunks.push(chunk);
      this.avail += chunk.length;
    }
  }

  consume(n) {
    this.pos += n;
    this.avail -= n;
    while (n > 0) {
      const c = this.chunks[0];
      if (c.length <= n) {
        n -= c.length;
        this.chunks.shift();
      } else {
        this.chunks[0] = c.subarray(n);
        n = 0;
      }
    }
  }

  async read(n) {
    await this.fill(n);
    if (this.avail < n) throw new Error("data.win ended early");
    const out = new Uint8Array(n);
    let off = 0;
    let idx = 0;
    let left = n;
    while (left > 0) {
      const c = this.chunks[idx++];
      const take = Math.min(left, c.length);
      out.set(c.subarray(0, take), off);
      off += take;
      left -= take;
    }
    this.consume(n);
    return out;
  }

  async skip(n) {
    while (n > 0) {
      if (this.avail <= 0) {
        const res = await this.reader.read();
        if (res.done || !res.value || !res.value.length) {
          throw new Error("data.win ended early");
        }
        const value = res.value;
        const take = Math.min(n, value.length);
        this.pos += take;
        n -= take;
        if (take < value.length) {
          this.chunks.push(value.subarray(take));
          this.avail += value.length - take;
        }
        continue;
      }
      const take = Math.min(n, this.avail);
      this.consume(take);
      n -= take;
    }
  }

  async collect(ranges) {
    ranges.sort((a, b) => a.start - b.start);
    const maxEnd = ranges.reduce((m, r) => Math.max(m, r.end), 0);
    let idx = 0;
    while (idx < ranges.length && this.pos < maxEnd) {
      const r = ranges[idx];
      if (this.pos >= r.end) {
        idx++;
        continue;
      }
      if (this.pos < r.start) {
        await this.skip(r.start - this.pos);
        continue;
      }
      const need = Math.min(r.end - this.pos, maxEnd - this.pos);
      const bytes = await this.read(need);
      if (!r.buf) r.buf = new Uint8Array(r.end - r.start);
      const at = this.pos - need - r.start;
      r.buf.set(bytes, at);
    }
  }
}
