// Serves mock.dat from a stream that produces a chunk only when one is read,
// starting with a chunk larger than the size that streamed data is delivered
// in, and that checks that nothing is read while the fetch is paused.
var realFetch = globalThis.fetch;
globalThis.fetch = async (url, options) => {
  if (!url.endsWith('mock.dat')) {
    return realFetch(url, options);
  }
  var sizes = [20 * 1024 * 1024, 65536, 65536, 65536, 65536];
  var offset = 0;
  return new Response(new ReadableStream({
    async pull(controller) {
      assert(!_isPaused(), 'read while paused');
      await new Promise((resolve) => setTimeout(resolve, 20));
      if (!sizes.length) {
        controller.close();
        return;
      }
      var chunk = new Uint8Array(sizes.shift());
      for (var i = 0; i < chunk.length; i++) {
        chunk[i] = (offset + i) >> 12;
      }
      offset += chunk.length;
      controller.enqueue(chunk);
    }
  }, {highWaterMark: 0}));
};
