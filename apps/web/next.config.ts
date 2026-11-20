import type { NextConfig } from "next";

const apiBaseUrl = process.env.API_BASE_URL;
const webOrigin = process.env.WEB_ORIGIN;

if (!apiBaseUrl || !webOrigin) {
  throw new Error("缺少 API_BASE_URL 或 WEB_ORIGIN。请在仓库根目录提供 .env。");
}

const nextConfig: NextConfig = {
  env: {
    NEXT_PUBLIC_API_BASE_URL: apiBaseUrl,
  },
  poweredByHeader: false,
  transpilePackages: ["@eh/api-client", "@eh/shared-types", "@eh/ui"],
};

export default nextConfig;
