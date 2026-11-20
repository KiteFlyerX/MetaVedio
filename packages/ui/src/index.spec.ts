import { describe, expect, it } from "vitest";
import { statusText } from "./index";

describe("statusText", () => {
  it("把状态显示成中文", () => {
    expect(statusText("ok")).toBe("正常");
    expect(statusText("degraded")).toBe("降级");
    expect(statusText("error")).toBe("失败");
  });
});
