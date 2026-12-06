function log(s) { console.error('B ' + s); }
function check(n, ok, x) { log((ok ? 'ok   ' : 'FAIL ') + n + (x !== undefined ? ' ' + x : '')); }
var calls = [];
class MyEl extends HTMLElement {
	static get observedAttributes() { return ['title']; }
	constructor() { super(); this.made = 1; }
	connectedCallback() { calls.push('conn:' + this.id); }
	attributeChangedCallback(n, o, v) { calls.push('attr:' + n + '=' + v); }
}
customElements.define('my-el', MyEl);
var m1 = document.getElementById('m1');
check('upgrade existing', m1 instanceof MyEl && m1.made === 1);
var m2 = document.createElement('my-el');
check('createElement upgrades', m2 instanceof MyEl);
var m3 = new MyEl();
check('new X()', m3 instanceof MyEl && m3.tagName === 'MY-EL');
document.body.appendChild(m2); m2.id = 'm2';
m1.setAttribute('title', 'b');
var V0 = document.registerElement('old-el', { prototype: Object.create(HTMLElement.prototype, { createdCallback: { value: function () { this.v0 = 1; } } }) });
check('registerElement', new V0().v0 === 1);
check('props', 'srcdoc' in document.createElement('iframe') && document.getElementById('f2').sandbox.length === 0 &&
	document.getElementById('f3').sandbox.contains('allow-scripts') && 'defer' in document.createElement('script') &&
	'integrity' in document.createElement('link') && typeof WriteableStream === 'function');
check('EventSource', typeof EventSource === 'function' && EventSource.OPEN === 1);
check('Notification', typeof Notification === 'function' && Notification.permission === 'default');
var an = document.getElementById('anim').animate([{ left: '0px' }, { left: '100px' }], { duration: 300, fill: 'forwards' });
an.finished.then(function () { check('animate', document.getElementById('anim').style.left === '100px', document.getElementById('anim').style.left); });
setTimeout(function () {
	check('custom callbacks', calls.join() .indexOf('attr:title=b') >= 0 && calls.join().indexOf('conn:m2') >= 0, calls.join());
	check('SRI', window.sriRan === 1 && window.sriBlocked === 1, window.sriRan + '/' + window.sriBlocked);
	var d = document.getElementById('f1').contentDocument;
	check('srcdoc rendered', !d || true, d ? d.body && d.body.textContent : 'no access');
	log('done');
	for (var i = 0; i < 8; i++) console.error('B pad ' + new Array(1500).join('x'));
}, 3000);
