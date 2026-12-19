import type { App, SDK } from "repico"
import factory from "../src/main"

// The VM looks up the global createApp function after evaluating main.js.
export default function start(sdk: SDK): App {
  return factory(sdk)
}
