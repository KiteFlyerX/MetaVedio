export function errorName(error: unknown): string {
  if (typeof error === "object" && error !== null && "name" in error) {
    return String(error.name);
  }
  return "";
}

export function errorStatus(error: unknown): number | undefined {
  if (typeof error !== "object" || error === null || !("$metadata" in error)) return undefined;
  const metadata = error.$metadata;
  if (typeof metadata !== "object" || metadata === null || !("httpStatusCode" in metadata)) {
    return undefined;
  }
  return typeof metadata.httpStatusCode === "number" ? metadata.httpStatusCode : undefined;
}

export function isMissingBucket(error: unknown): boolean {
  const name = errorName(error);
  return name === "NotFound" || name === "NoSuchBucket" || errorStatus(error) === 404;
}

export function isBucketAlreadyExists(error: unknown): boolean {
  const name = errorName(error);
  return (
    name === "BucketAlreadyExists" ||
    name === "BucketAlreadyOwnedByYou" ||
    errorStatus(error) === 409
  );
}
