import { compose } from "./docker-runner.mjs";

const result = compose(process.argv.slice(2), { stdio: "inherit" });
if (result.error && result.status !== 0) {
  console.error(result.stderr || result.error.message);
}
process.exit(result.status ?? 1);
