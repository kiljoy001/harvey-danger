import { add, NAME } from "./math.js";
import * as util from "./util.cjs";
import power from "./power.js";

print("sum=" + add(2, 3));
print(NAME + " " + util.shout("ok") + " " + util.twice(4));
print("pow=" + power(2, 10));
