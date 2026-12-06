// port/test/module_test.html: runs, then throws; its script still fires load
import { NAME } from './sub/util.js';
document.getElementById('r10').textContent = '10 ran, threw';
throw new Error('thrown on purpose from ' + NAME);
