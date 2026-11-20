import type { HealthReport } from "@eh/shared-types";
import { isHealthReport } from "@eh/shared-types";

export async function getHealth(baseUrl: string): Promise<HealthReport> {
  let response: Response;
  try {
    response = await fetch(new URL("/health", baseUrl));
  } catch (error) {
    const message = error instanceof Error ? error.message : String(error);
    throw new Error(`无法连接 API（${baseUrl}）：${message}`);
  }

  let body: unknown;
  try {
    body = await response.json();
  } catch {
    throw new Error(`健康检查没有返回 JSON（HTTP ${response.status}）`);
  }

  if (!isHealthReport(body)) {
    throw new Error(`健康检查返回了无法识别的内容（HTTP ${response.status}）`);
  }
  return body;
}
