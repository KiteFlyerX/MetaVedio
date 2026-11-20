import { describe, expect, it } from "vitest";
import { isBucketAlreadyExists, isMissingBucket } from "./s3-errors";

describe("s3 errors", () => {
  it("把不存在的桶识别为可创建", () => {
    expect(isMissingBucket({ name: "NotFound" })).toBe(true);
    expect(isMissingBucket({ name: "NoSuchBucket" })).toBe(true);
    expect(isMissingBucket({ $metadata: { httpStatusCode: 404 } })).toBe(true);
    expect(isMissingBucket({ name: "AccessDenied" })).toBe(false);
  });

  it("把已存在的桶视为成功", () => {
    expect(isBucketAlreadyExists({ name: "BucketAlreadyOwnedByYou" })).toBe(true);
    expect(isBucketAlreadyExists({ $metadata: { httpStatusCode: 409 } })).toBe(true);
  });
});
