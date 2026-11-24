import { migrate } from "./migrate";
import { seed } from "./seed";
import { setUserRole } from "./user-role";

const databaseUrl = process.env.DATABASE_URL;
if (!databaseUrl) {
  console.error(JSON.stringify({ level: "error", service: "db", msg: "缺少环境变量 DATABASE_URL" }));
  process.exit(1);
}

const command = process.argv[2];
const action = command === "user-role"
  ? setUserRole(databaseUrl, process.env.EH_ACCOUNT_EMAIL, process.env.EH_ACCOUNT_ROLE)
  : command === "seed" ? seed(databaseUrl) : migrate(databaseUrl);

action
  .then((result) => {
    console.log(JSON.stringify({ level: "info", service: "db", command, result: result ?? "ok" }));
  })
  .catch((error: unknown) => {
    const message = error instanceof Error ? error.message : String(error);
    console.error(JSON.stringify({ level: "error", service: "db", msg: message }));
    process.exit(1);
  });
