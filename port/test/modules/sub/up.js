// port/test/module_test.html: "../" and the same module by another path
import counter from '../counter.js';
import { NAME } from '../sub/util.js';
export const fromUp = 'counter:' + counter.count;
export { NAME };
