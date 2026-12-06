// port/test/module_test.html: imports a file that doesn't exist, so it
// must not run (its fetch succeeded, so no error event either)
import { nothing } from './no_such_module.js';
mark('r7', false, '7 module with a missing import ran');
