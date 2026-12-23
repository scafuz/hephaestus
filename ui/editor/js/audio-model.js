/*
 * Audio setup choices (the Audio panel): which device gives the outputs, which
 * the inputs (another device = the engine pairs them), the sample rate and the
 * buffer size, from the engine's device.list. Pure, never mutates.
 *
 * A choice: { output: uid, input: uid ('' = none yet, or inputs from a file),
 *             rate: Hz | null (automatic), buffer: frames }.
 * Plain script: window.HepAudioModel; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const SIM = 'hep.sim';
  const MIN_BUFFER = 16;
  const MAX_BUFFER = 4096;

  const find = (list, uid) => list.devices.find((d) => d.uid === uid);
  const fromFile = (list) => Boolean(list.inputsFromFile);

  /** Devices with inputs (simulation first, as the engine lists it). */
  function inputs(list) { return list.devices.filter((d) => d.inputs > 0); }
  /** Devices with outputs. */
  function outputs(list) { return list.devices.filter((d) => d.outputs > 0); }

  /** The devices a choice runs on: one, or the input and the output one. */
  function ends(list, choice) {
    const out = find(list, choice.output);
    if (!out) return [];
    if (fromFile(list) || !choice.input || choice.input === choice.output) return [out];
    const inp = find(list, choice.input);
    return inp ? [inp, out] : [];
  }

  /** Rates every device of the choice offers, ascending. */
  function rates(list, choice) {
    const devs = ends(list, choice);
    if (!devs.length || (!fromFile(list) && !choice.input)) return [];
    return devs.map((d) => d.commonSampleRates || [])
      .reduce((shared, r) => shared.filter((x) => r.includes(x)));
  }

  /** Powers of two inside the buffer range every device of the choice accepts. */
  function buffers(list, choice) {
    const devs = ends(list, choice);
    if (!devs.length) return [];
    const lo = Math.max(MIN_BUFFER, ...devs.map((d) => (d.bufferFrames && d.bufferFrames.min) || 0));
    const hi = Math.min(MAX_BUFFER, ...devs.map((d) => (d.bufferFrames && d.bufferFrames.max) || MAX_BUFFER));
    const out = [];
    for (let n = MIN_BUFFER; n <= hi; n *= 2) if (n >= lo) out.push(n);
    return out.length ? out : [lo];
  }

  // Keeps rate and buffer when still possible: a rate no longer shared goes back
  // to automatic, a buffer out of range to the nearest size allowed.
  function settle(list, choice) {
    const r = rates(list, choice);
    const b = buffers(list, choice);
    const rate = choice.rate !== null && r.includes(choice.rate) ? choice.rate : null;
    const buffer = !b.length || b.includes(choice.buffer) ? choice.buffer
      : b.reduce((best, n) => (Math.abs(n - choice.buffer) < Math.abs(best - choice.buffer) ? n : best));
    return { output: choice.output, input: choice.input, rate, buffer };
  }

  /** What is running now. */
  function initial(list, hello) {
    const input = fromFile(list) ? '' : (list.currentInput || list.current);
    return { output: list.current, input, rate: hello.sampleRate || null, buffer: hello.bufferFrames };
  }

  // The system device of that direction if it suits, else the first that does, else the system one.
  const defaultOf = (devs, flag, suits) => {
    const real = devs.filter((d) => d.uid !== SIM);
    const pick = real.find((d) => d[flag] && suits(d)) || real.find(suits) || real.find((d) => d[flag]) || real[0];
    return pick ? pick.uid : '';
  };
  const sharesRate = (a) => (b) => (b.commonSampleRates || []).some((r) => (a.commonSampleRates || []).includes(r));

  /** New output device; the input follows when it has to (simulation, or no input yet). */
  function withOutput(list, choice, uid) {
    let input = choice.input;
    if (fromFile(list)) input = '';
    else if (uid === SIM) input = SIM;
    else if (!input || input === SIM) {
      const own = find(list, uid);
      input = own && own.inputs > 0 ? uid : defaultOf(inputs(list), 'defaultInput', own ? sharesRate(own) : () => true);
    }
    return settle(list, { output: uid, input, rate: choice.rate, buffer: choice.buffer });
  }

  /** New input device; the output follows only out of the simulation. */
  function withInput(list, choice, uid) {
    let output = choice.output;
    if (uid === SIM) output = SIM;
    else if (output === SIM) {
      const own = find(list, uid);
      output = own && own.outputs > 0 ? uid : defaultOf(outputs(list), 'defaultOutput', () => true);
    }
    return settle(list, { output, input: uid, rate: choice.rate, buffer: choice.buffer });
  }

  /** Both ends set and at least one shared rate. */
  function usable(list, choice) {
    return Boolean(choice.output) && (fromFile(list) || Boolean(choice.input)) && rates(list, choice).length > 0;
  }

  /** The device.select fields. */
  function request(choice) {
    const paired = choice.input && choice.input !== choice.output;
    return { device: choice.output, inputDevice: paired ? choice.input : null, sampleRate: choice.rate, bufferFrames: choice.buffer };
  }

  const bufferMs = (frames, rate) => (frames / rate) * 1000;

  const api = { SIM, inputs, outputs, rates, buffers, initial, withOutput, withInput, usable, request, bufferMs };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepAudioModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
