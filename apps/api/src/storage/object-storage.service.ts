import {
  CreateBucketCommand,
  DeleteObjectCommand,
  GetObjectCommand,
  HeadBucketCommand,
  PutObjectCommand,
  S3Client,
} from "@aws-sdk/client-s3";
import { Inject, Injectable } from "@nestjs/common";
import type { ApiEnv } from "@eh/shared-types";
import { ENV } from "../tokens";
import { isBucketAlreadyExists, isMissingBucket } from "./s3-errors";

export function createS3Client(env: ApiEnv): S3Client {
  process.env.AWS_REQUEST_CHECKSUM_CALCULATION ??= "WHEN_REQUIRED";
  process.env.AWS_RESPONSE_CHECKSUM_VALIDATION ??= "WHEN_REQUIRED";
  return new S3Client({
    region: env.S3_REGION,
    endpoint: env.S3_ENDPOINT,
    forcePathStyle: env.S3_FORCE_PATH_STYLE,
    credentials: {
      accessKeyId: env.S3_ACCESS_KEY_ID,
      secretAccessKey: env.S3_SECRET_ACCESS_KEY,
    },
  });
}

@Injectable()
export class ObjectStorageService {
  private readonly client: S3Client;

  constructor(@Inject(ENV) private readonly env: ApiEnv) {
    this.client = createS3Client(env);
  }

  async ensureBuckets(): Promise<void> {
    for (const bucket of [this.env.S3_BUCKET_ASSETS, this.env.S3_BUCKET_RENDERS]) {
      try {
        await this.client.send(new HeadBucketCommand({ Bucket: bucket }));
      } catch (error) {
        if (!isMissingBucket(error)) throw error;
        try {
          await this.client.send(new CreateBucketCommand({ Bucket: bucket }));
        } catch (createError) {
          if (!isBucketAlreadyExists(createError)) throw createError;
        }
      }
    }
  }

  async headBuckets(): Promise<void> {
    for (const bucket of [this.env.S3_BUCKET_ASSETS, this.env.S3_BUCKET_RENDERS]) {
      await this.client.send(new HeadBucketCommand({ Bucket: bucket }));
    }
  }

  async probeRoundTrip(): Promise<void> {
    const key = `_probe/phase1-${Date.now()}.txt`;
    const body = "electronic-hollywood";
    await this.client.send(
      new PutObjectCommand({
        Bucket: this.env.S3_BUCKET_ASSETS,
        Key: key,
        Body: body,
      }),
    );
    try {
      const got = await this.client.send(
        new GetObjectCommand({
          Bucket: this.env.S3_BUCKET_ASSETS,
          Key: key,
        }),
      );
      const text = await got.Body?.transformToString();
      if (text !== body) {
        throw new Error("对象存储写入后读取不一致");
      }
    } finally {
      await this.client.send(
        new DeleteObjectCommand({
          Bucket: this.env.S3_BUCKET_ASSETS,
          Key: key,
        }),
      );
    }
  }
}
