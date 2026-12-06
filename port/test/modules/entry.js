// Entry module for port/test/module_test.html
import { twice, NAME } from './sub/util.js';
import counter from './counter.js';
import * as up from './sub/up.js';

var topLevel = 'module scope';
order.push('entry');

mark('r1', twice(2) === 4 && NAME === 'util' && up.fromUp === 'counter:1',
	'1 external module: twice(2)=' + twice(2) + ' NAME=' + NAME +
	' up=' + up.fromUp);
mark('r2', counter.count === 1, '2 shared import evaluated ' +
	counter.count + ' time(s)');
mark('r3', typeof window.topLevel === 'undefined',
	'3 top-level var is ' + (typeof window.topLevel === 'undefined' ?
	'module scoped' : 'global'));
mark('r11', /\/modules\/entry\.js$/.test(import.meta.url) &&
	/\/modules\/sub\/util\.js$/.test(import.meta.resolve('./sub/util.js')),
	'11 import.meta.url: ' + import.meta.url.replace(/.*\/test\//, '.../') +
	', resolve ok');
mark('r8', document.currentScript === null,
	'8 currentScript in module: ' + document.currentScript);
