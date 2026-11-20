export function heartbeatValue(now: Date): string {
  return JSON.stringify({ service: "worker", time: now.toISOString() });
}
