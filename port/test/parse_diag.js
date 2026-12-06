
function log(s){ console.error('D '+s); }
function chk(n, v){ if(!v) log('FAIL '+n); }
(function(){ try {
            var result = true;
            var e = document.createElement('div');

            try {
                e.innerHTML = "<div<div>";
                chk('parsing.tokenizer 1', e.firstChild && e.firstChild.nodeName == "DIV<DIV");

                e.innerHTML = "<div foo<bar=''>";
                chk('parsing.tokenizer 2', e.firstChild.attributes[0].nodeName == "foo<bar" || e.firstChild.attributes[0].name == "foo<bar");

                e.innerHTML = "<div foo=`bar`>";
                chk('parsing.tokenizer 3', e.firstChild.getAttribute("foo") == "`bar`");

                e.innerHTML = "<div \"foo=''>";
                chk('parsing.tokenizer 4', e.firstChild && (e.firstChild.attributes[0].nodeName == "\"foo" || e.firstChild.attributes[0].name == "\"foo"));

                e.innerHTML = "<a href='\nbar'></a>";
                chk('parsing.tokenizer 5', e.firstChild && e.firstChild.getAttribute("href") == "\nbar");

                e.innerHTML = "<!DOCTYPE html>";
                chk('parsing.tokenizer 6', e.firstChild == null);

                e.innerHTML = "\u000D";
                chk('parsing.tokenizer 7', e.firstChild && e.firstChild.nodeValue == "\u000A");

                e.innerHTML = "&lang;&rang;";
                chk('parsing.tokenizer 8', e.firstChild.nodeValue == "\u27E8\u27E9");

                e.innerHTML = "&apos;";
                chk('parsing.tokenizer 9', e.firstChild.nodeValue == "'");

                e.innerHTML = "&ImaginaryI;";
                chk('parsing.tokenizer 10', e.firstChild.nodeValue == "\u2148");

                e.innerHTML = "&Kopf;";
                chk('parsing.tokenizer 11', e.firstChild.nodeValue == "\uD835\uDD42");

                e.innerHTML = "&notinva;";
                chk('parsing.tokenizer 12', e.firstChild.nodeValue == "\u2209");

                e.innerHTML = '<?import namespace="foo" implementation="#bar">';
                chk('parsing.tokenizer 13', e.firstChild && e.firstChild.nodeType == 8 && e.firstChild.nodeValue == '?import namespace="foo" implementation="#bar"');

                e.innerHTML = '<!--foo--bar-->';
                chk('parsing.tokenizer 14', e.firstChild && e.firstChild.nodeType == 8 && e.firstChild.nodeValue == 'foo--bar');

                e.innerHTML = '<![CDATA[x]]>';
                chk('parsing.tokenizer 15', e.firstChild && e.firstChild.nodeType == 8 && e.firstChild.nodeValue == '[CDATA[x]]');

                e.innerHTML = "<textarea><!--</textarea>--></textarea>";
                chk('parsing.tokenizer 16', e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--");

                e.innerHTML = "<textarea><!--</textarea>-->";
                chk('parsing.tokenizer 17', e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--");

                e.innerHTML = "<style><!--</style>--></style>";
                chk('parsing.tokenizer 18', e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--");

                e.innerHTML = "<style><!--</style>-->";
                chk('parsing.tokenizer 19', e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--");
            } catch (e) {
                result = false;
            }

            } catch(x){ log('parsing.tokenizer exception '+x); } })();
(function(){ try {
            var result = true;
            var e = document.createElement('div');

            try {
                var h = document.createElement("html");
                h.innerHTML = "";
                chk('parsing.tree 1', h.firstChild && h.firstChild.nodeName == "HEAD" && h.lastChild.nodeName == "BODY" && h.firstChild.nextSibling == h.lastChild);
            } catch (e) {
                result = false;
            }

            try {
                var t = document.createElement("table");
                t.innerHTML = "<col>";
                chk('parsing.tree 2', t.firstChild && t.firstChild.nodeName == "COLGROUP");
            } catch (e) {
                result = false;
            }

            e.innerHTML = "<ul><li>A </li> <li>B</li></ul>";
            chk('parsing.tree 3', e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.firstChild && e.firstChild.firstChild.firstChild.nodeValue == "A ");

            e.innerHTML = "<table><form><input type=hidden><input></form><div></div></table>";
            chk('parsing.tree 4', e.firstChild &&
                e.firstChild.nodeName == "INPUT" &&
                e.firstChild.nextSibling &&
                e.firstChild.nextSibling.nodeName == "DIV" &&
                e.lastChild.nodeName == "TABLE" &&
                e.firstChild.nextSibling.nextSibling == e.lastChild &&
                e.lastChild.firstChild &&
                e.lastChild.firstChild.nodeName == "FORM" &&
                e.lastChild.firstChild.firstChild == null &&
                e.lastChild.lastChild.nodeName == "INPUT" &&
                e.lastChild.firstChild.nextSibling == e.lastChild.lastChild);

            e.innerHTML = "<i>A<b>B<p></i>C</b>D";
            chk('parsing.tree 5', e.firstChild &&
                e.childNodes.length == 3 &&
                e.childNodes[0].nodeName == "I" &&
                e.childNodes[0].childNodes.length == 2 &&
                e.childNodes[0].childNodes[0].nodeValue == "A" &&
                e.childNodes[0].childNodes[1].nodeName == "B" &&
                e.childNodes[0].childNodes[1].childNodes.length == 1 &&
                e.childNodes[0].childNodes[1].childNodes[0].nodeValue == "B" &&
                e.childNodes[1].nodeName == "B" &&
                e.childNodes[1].firstChild == null &&
                e.childNodes[2].nodeName == "P" &&
                e.childNodes[2].childNodes.length == 2 &&
                e.childNodes[2].childNodes[0].nodeName == "B" &&
                e.childNodes[2].childNodes[0].childNodes.length == 2 &&
                e.childNodes[2].childNodes[0].childNodes[0].nodeName == "I" &&
                e.childNodes[2].childNodes[0].childNodes[0].firstChild == null &&
                e.childNodes[2].childNodes[0].childNodes[1].nodeValue == "C" &&
                e.childNodes[2].childNodes[1].nodeValue == "D");

            e.innerHTML = "<div></div>";
            chk('parsing.tree 6', e.firstChild && "namespaceURI" in e.firstChild && e.firstChild.namespaceURI == "http://www.w3.org/1999/xhtml");

            } catch(x){ log('parsing.tree exception '+x); } })();
var x=new XMLHttpRequest(); x.open('GET','diag_doc.html'); x.responseType='document';
x.onreadystatechange=function(){ if(x.readyState==4){ var d=x.responseXML; log('xhrdoc '+(d?typeof d:'null')+' title=['+(d&&d.title)+'] resp='+(x.response===d)); fin(); } };
x.send(); setTimeout(function(){ log("xhr timeout rs="+x.readyState); fin(); }, 3000);
function fin(){ log('done'); for(var i=0;i<8;i++) console.error('D pad '+new Array(1500).join('x')); }
