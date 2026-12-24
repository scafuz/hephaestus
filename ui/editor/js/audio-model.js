/*
 * Audio setup choices (the Audio panel): which device gives the outputs, which
 * the inputs (another device = the engine pairs them), the sample rate and the
 * buffer size, from the engine's device.list. Pure, never mutates.
 *
 * A choice: { output: uid, input: uid ('' = none yet, or inputs from a file),
 *             rate: Hz | null (automatic), buffer: frames }.
 * Two different devices run together only when both are `pairable` and share
 * a `driver` (Windows: ASIO drives one interface, WASAPI endpoints pair).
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

  const isSim = (d) => d.uid === SIM;
  // Missing fields (an older engine) mean: pairable, one driver.
  const canJoin = (a, b) => a.uid === b.uid || (!isSim(a) && !isSim(b) && a.pairable !== false
    && b.pairable !== false && (a.driver || '') === (b.driver || ''));
  const joinable = (devs, other) => devs.filter((d) => isSim(d) || !other || canJoin(d, other));

  /** Inputs that can run with this output (the simulation is always offered). */
  function inputsFor(list, outputUid) { return joinable(inputs(list), find(list, outputUid)); }
  /** Outputs that can run with this input. */
  function outputsFor(list, inputUid) { return joinable(outputs(list), find(list, inputUid)); }

  /** More than one driver among the real devices: name it next to each device. */
  function showDrivers(list) {
    return new Set(list.devices.filter((d) => !isSim(d) && d.driver).map((d) => d.driver)).size > 1;
  }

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
    else {
      const own = find(list, uid);
      const current = find(list, input);
      if (!input || input === SIM || (own && current && !canJoin(own, current))) {
        input = own && own.inputs > 0 ? uid
          : defaultOf(inputsFor(list, uid), 'defaultInput', own ? sharesRate(own) : () => true);
      }
    }
    return settle(list, { output: uid, input, rate: choice.rate, buffer: choice.buffer });
  }

  /** New input device; the output follows only out of the simulation. */
  function withInput(list, choice, uid) {
    let output = choice.output;
    if (uid === SIM) output = SIM;
    else {
      const own = find(list, uid);
      const current = find(list, output);
      if (output === SIM || (own && current && !canJoin(own, current))) {
        output = own && own.outputs > 0 ? uid : defaultOf(outputsFor(list, uid), 'defaultOutput', () => true);
      }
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

  const api = { SIM, inputs, outputs, inputsFor, outputsFor, showDrivers, rates, buffers, initial, withOutput, withInput, usable, request, bufferMs };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepAudioModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
