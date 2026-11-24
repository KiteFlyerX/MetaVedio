import type { INestApplication } from "@nestjs/common";
import { DocumentBuilder, SwaggerModule } from "@nestjs/swagger";

export const SWAGGER_PATH = "api/docs";

export function setupSwagger(app: INestApplication): void {
  const config = new DocumentBuilder()
    .setTitle("Electronic Hollywood API")
    .setDescription("本地离线版 API，包含健康检查、账户和私有资产草稿。浏览器会话要求请求来自配置的 Web Origin。")
    .addBearerAuth()
    .addBearerAuth({ type: "http", scheme: "bearer" }, "ue")
    .setVersion("0.1.0")
    .build();
  const document = SwaggerModule.createDocument(app, config);
  SwaggerModule.setup(SWAGGER_PATH, app, document);
}
