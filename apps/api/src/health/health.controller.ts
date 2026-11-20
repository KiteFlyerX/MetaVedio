import { Controller, Get, HttpException, HttpStatus, Inject } from "@nestjs/common";
import { ApiOkResponse, ApiOperation, ApiResponse, ApiTags } from "@nestjs/swagger";
import { healthHttpStatus, type HealthReport } from "@eh/shared-types";
import { HealthService } from "./health.service";

const healthSchema = {
  type: "object",
  required: ["status", "service", "time", "checks"],
  properties: {
    status: { type: "string", enum: ["ok", "degraded"] },
    service: { type: "string" },
    time: { type: "string", format: "date-time" },
    checks: { type: "object", additionalProperties: true },
  },
} as const;

@ApiTags("health")
@Controller("health")
export class HealthController {
  constructor(@Inject(HealthService) private readonly health: HealthService) {}

  @Get("live")
  @ApiOperation({ summary: "进程存活检查" })
  live(): { status: "ok"; service: string; time: string } {
    return { status: "ok", service: "api", time: new Date().toISOString() };
  }

  @Get()
  @ApiOperation({ summary: "依赖就绪检查" })
  @ApiOkResponse({ schema: healthSchema })
  @ApiResponse({ status: 503, schema: healthSchema })
  async ready(): Promise<HealthReport> {
    const report = await this.health.check();
    if (healthHttpStatus(report) !== 200) {
      throw new HttpException(report, HttpStatus.SERVICE_UNAVAILABLE);
    }
    return report;
  }
}
