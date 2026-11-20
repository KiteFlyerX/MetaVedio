import type { CheckStatus, ServiceStatus } from "@eh/shared-types";

export function statusText(status: ServiceStatus | CheckStatus): string {
  switch (status) {
    case "ok":
      return "正常";
    case "degraded":
      return "降级";
    case "error":
      return "失败";
  }
}
